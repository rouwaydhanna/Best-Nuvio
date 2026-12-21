// Playback screen, in the format of OUR WEB APP.
//
// The reference changed: this legacy variant follows the web app's player (the
// #playerUiRoot block in css/components.css), not the Apple TV app's that the
// nuvio-native prototype draws. What came from there is the MECHANICS — focus
// spring, auto-hide, pipeline hole — because that part isn't a matter of style.
// The arrangement and measures are the web's, noted one by one below.
//
// webOS Enhanced separates the playback actions into pills in the bottom left
// corner and the quick actions in the right corner above the bar. Elapsed and
// remaining time sit below the bar, and the title logo replaces the text when
// already loaded.
//
// These are three behaviours observed on the device, and each changes the whole
// drawing:
//
// 1. While playing, the screen is ONLY the frame. Zero interface. No
// residual bar, no corner clock — what appears over the image
// when nobody asked is noise.
// 2. Any direction on the D-pad RAISES the controls from the bottom. They don't
//   blink
// in: they come in with a spring, sliding from below, along with the veil.
// 3. Still for a few seconds, they disappear by themselves — but not while the
//   video
// is paused. Paused without controls the user stares at a
// frozen frame without knowing what happened.
#include "player.h"
#include "osdbhash.h"
#include "sleep.h"
#include "data.h"
#include "progress.h"
#include "profiles.h"
#include "trailer.h"
#include "langs.h"
#include "lang.h"
#include "posplay.h"
#include "extras.h"
#include "video.h"
#include "addons.h"
#if defined(NV_MAC_VIDEO)
#include "video_mac.h"
#endif
#include "tracks.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "catalog.h"
#include "series_alias.h"
#include "hero_art.h"
#include "live_color.h"

// THE TIZEN SHELL NEEDS TO KNOW IF THE PLAYER IS ON SCREEN.
// tools/tizen-shell.html translates the Samsung remote's media keys (play/pause,
// stop, forward, rewind) into the keys this file already understands — and can
// only do that while the player exists. Outside it, play/pause would become "OK"
// on whatever was focused, including a menu item that marks something as watched.
// A stray OK already did exactly that once on the owner's account (#36). The
// notice is given on the THREE transitions of `aberto`, and only on them: nothing
// per frame.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
static void notifyShellIsOpen(int v) { EM_ASM({ window.nvPlayerIsOpen = $0; }, v); }
#else
static void notifyShellIsOpen(int v) { (void)v; }
#endif
#include "trakt.h"
#include "sync.h"
#include "parental.h"
#include "episodes.h"
#include "streams.h"
#include "badges.h"
#include "subtitle.h"
#include "ass_render.h"
#include "subtitle_engine.h"
#include "imgsub.h"
#include "guests.h"
#include "person.h"
#include "intro.h"
#include "seekr.h"
#include "queue.h"
#include "seekr_view.h"
#include "watched.h"     /* end of episode/movie for Simkl and the account */
#include "watched_ep.h"   /* the "watched" check in the episode list (issue #100) */
#include "pause_screen.h"
#include "home.h"
#include "discovery.h"
#include "guide.h"
#include "epg.h"
#include "settings.h"
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>   // strcasecmp, to compare the pipeline's hdrType
#include <math.h>
#include "pointer.h"

// How long the controls stay up without receiving a key. Measured by eye on the
// device: close to 4s. Less than that and the user loses the bar mid-read; much
// more and the interface disappears too late and gets in the way of the scene.
#define PLR_HIDES_MS   5000u   // after the LAST key, never counted from when they appeared
// 10s jump of forward/rewind. It's the Apple remote's step, and it only applies
// with the controls up: blindly, an arrow would be an invisible jump.
#define PLR_JUMP_SEC    10.0f
// HELD FORWARD: the step grows while the key keeps repeating. Without this,
// crossing half an hour of movie at 10 s per press is 180 presses — that was
// the complaint. The steps double and stop at 120 s: more than that and it's
// impossible to stop where you want, because each repeat jumps more than the
// person can read.
#define PLR_JUMP_D1      6     // repeticoes ate 30 s
#define PLR_JUMP_D2     14     // ate 60 s
#define PLR_JUMP_D3     26     // ate 120 s
// With no key for this long, the scrub ends: sends the position to the pipeline
// and resumes. 420 ms is longer than the remote's repeat interval (close to 100
// ms on the C9) and shorter than the reaction time of someone who let go on
// purpose.
#define PLR_SCRUB_END_MS  420u
// The jump is confirmed right after the key stops, but the image needs to stay
// long enough for the person to recognize the chosen frame.
#define PLR_PREVIEW_MS    2800u
// Fallback duration, in seconds, for when the catalog's `meta` brings no movie
// runtime (series bring "3 seasons", which isn't a duration of anything). 1h54
// is just a plausible number so the layout has something to show — as soon as
// the real video comes in, the duration comes from the decoder and this
// constant dies.
#define PLR_DUR_DEFAULT   (114.0f * 60.0f)
// Geometry of the controls block, bottom to top. Everything anchored at the
// screen's BASE:
// it's what doesn't move when the block slides in.
// ---------------------------------------------------------------------------
// WEB APP PLAYER MEASURES
//
// This screen no longer follows the Apple app's player: it follows our web app,
// which is the reference for this legacy variant. The values are the CSS ones
// resolved at 1920x1080, which is where the app runs — in the file they're
// min(Xvw, Ypx) and the TV always hits the ceiling. Each one's origin is noted
// so it can be checked.
//
// The webOS override in components-60.css sets 64px for buttons, 34px for
// icons, 6/14px track, 64px side margin and 48px at the base. We keep only the
// 300/400px gradients that keep text readable over bright video.
#define PLR_PAD_X         64.0f
#define PLR_PAD_Y         48.0f
// Side margin of the footer content, including the progress track.
#define PLR_MARGIN        64.0f
#define PLR_BTN_D         64.0f
#define PLR_BTN_GAP        8.0f
// The bar takes focus via the D-pad and thickens from 6 to 14px, as on webOS.
// The radius is a fraction of the height in this API: 0.5 represents the CSS
// capsule.
#define PLR_RAIL_H       6.0f
#define PLR_RAIL_H_FOCUS 14.0f
#define PLR_RAIL_R       0.5f
#define PLR_GAP_BAR     20.0f
#define PLR_GAP_ROW       16.0f
#define PLR_TIME_H        31.0f
#define PLR_TIME_GAP      12.0f
#define PLR_GRAD_LOW   400.0f
#define PLR_GRAD_TOP    300.0f
// #f5f5f5 = --secondary-color, which is what fills the bar on the web.
#define PLR_FILL_C      (245.0f / 255.0f)

#define PLR_ICON_H       34.0f
// How far the block slides down when hidden. Small on purpose:
// what makes the movement readable isn't the distance, it's the spring added to
// the fade.
#define PLR_SLIDE       46.0f
// Parental guide (.player-parental-*): bar of 6, list indented 20, line of 36
// with 4 gap. They don't go through the ATV block's x2 conversion — the base
// rule isn't redone there.
#define PG_BAR_W         6.0f
// How long the parental guide stays on screen, counting from the first frame
// with an image, and how long the final fade lasts. After that it doesn't come
// back in this playback.
//
// IT WAS SEVEN SECONDS, and the math that justified it measured READING, not
// frames. Seven seconds is enough to read four short lines at 60 fps. On the
// #31 reporter's Samsung the app ran at 1.3-2.6 fps in bad stretches (see #33):
// the staggered entrance alone takes ~1 s, and the full seven seconds fit in
// about TEN drawn frames. For whoever sits in front of the TV that's exactly
// the report — "it appears for a split second and disappears".
//
// Twelve seconds don't fix the fps, and that's not what they're for: they make
// the notice survive a slow device, which is the only thing this number can do
// on its own.
#define PG_SEC_TOTAL      12.0f
// After this the notice no longer comes in: it's a start-of-movie notice, and
// the response may arrive late. See the note in the drawing.
#define PG_LIMIT_SEC     45.0f
#define PG_SEC_OUT       0.8f
#define PG_LIST_PADX     20.0f
#define PG_LINE_H        36.0f
#define PG_LINE_GAP       4.0f
// The veil became the web's two gradients (PLR_GRAD_TOP/BAIXO). It exists so
// text reads over the image — without it, a bright scene erases the title's
// name.

// Ordem de foco do Enhanced webOS: ações de reprodução e, em seguida, ações
// rápidas. A barra de progresso continua como alvo separado.
// 1.6 ROW (measured on Roro's recording of Better Nuvio 1.6.18): one row under
// the bar. Left: play/pause, back 10 s, forward 10 s, restart. Right: episodes,
// up next, cast, playback, next episode, sources, aspect ratio. The focused
// button opens into a pill with its name; DOWN on the row opens "Audio and
// subtitles". CC/AUDIO/INFO/MORE stay as ids for the code that still asks for
// them, but they are no longer buttons.
enum { PLR_PLAY, PLR_BACK10, PLR_ADVANCE10, PLR_RESTART,
       PLR_EPISODES, PLR_UP_NEXT, PLR_CAST, PLR_PLAYBACK, PLR_NEXT,
       PLR_SOURCES, PLR_ASPECT,
       PLR_CC, PLR_AUDIO, PLR_INFO, PLR_MORE,
       PLR_NBTNS };
#define PLR_GROUP_DIR PLR_EPISODES
// Side panels opened from the row (cast, playback). 0 = none.
enum { PNL_NONE, PNL_CAST, PNL_PLAYBACK, PNL_QUEUE, PNL_ASPECT, PNL_PERSON };
static int panelSide, panelFocus, panelTop;
static int personBack;   // Cast row to return to from a filmography
static int sheetIsOpen, sheetPaused;
static Uint32 endSince; static int endHandled;   // end-of-stream fallback
static char pedQueue[32];   // queued title picked in the Up next panel, for app.c
static int queueOthers(int out[QUEUE_MAX]);   // Audio and subtitles sheet state seen last frame

// Scrub in progress: while it applies, posSec belongs to the OWNER and not the
// pipeline.
static int    scrubbing, scrubSteps, scrubWasPlaying;
static Uint32 scrubLast;
static Uint32 previewUntil;
static float  deltaTarget, seekGrows;   // summed seek in s for the "+0:50" pill (markDelta)
static Uint32 deltaUntil;
static float  previewSec;

static int   is_open = 0, leaving = 0, askedQuit = 0;
static int   idx = 0;
static int   is_playing = 1;
// Focused button on the transport row. Starts on PLAY because that's the answer
// nine out of ten openings want: the finger stops at the center and OK decides.
static int   button = PLR_PLAY;
// Keeps the last transport action while visiting CC/Audio/Sources. Coming down
// from the bar, the D-pad returns to it without forcing a trip through the
// shortcuts from the left.
static int   buttonTransport = PLR_PLAY;
static int   moreActions = 0, statsVisible = 0;
// The progress bar is a focus target, as on the web: `.player-progress-shell`
// thickens from 6 to 10px and lightens the track when focused. It's OUTSIDE the
// button enum because it isn't a button — OK on it doesn't 'press' anything,
// and LEFT/RIGHT change meaning (seek, instead of moving focus).
static int   barFocus = 0;
static int   visible = 0;          // controls target (1 = up)
static float anim = 0.0f;          // 0..1 seguindo `visivel`, por mola
// ONLY THE BAR (#128). A seek that starts with the controls hidden (#121)
// raises only the track and time: title, buttons, clock and badges stay out,
// because whoever seeks a point in the movie is looking at the video, and the
// rest of the interface in front of it "distracts". Any other key (DOWN, OK,
// UP) or the pointer brings back the whole controls, as before. `cheio` is the
// spring
// for that rest: 0 with only the bar, 1 with everything.
static int   soBar = 0;
static float full = 1.0f;
// SUBTITLES ABOVE THE CONTROLS (1.6.24, NuvioTV 1.1.0). The draw measures how
// far the bottom subtitle stack must rise to clear what the controls show at
// rest (`subUpTarget`, px); the update springs `subUpA` toward it while the
// controls are up and back to 0 as they hide, so the lines glide with the bar.
static float subUpTarget = 0.0f, subUpA = 0.0f;
static float focusB[PLR_NBTNS];     // focus spring of each button
static float entry = 0.0f;       // 0..1 open/close fade of the screen
static Uint32 lastInput = 0;
// Focus on the "Skip intro/recap" button. It's a real focus target on the web
// (.player-skip-intro-btn.focused); here it lives ABOVE the bar: UP from the
// bar goes to it, DOWN returns, OK skips. When the controls wake with a segment
// on air focus is already born on it — it's what the hand does: "up" and OK.
static int skipFocus = 0;
static int spanSkippable(double *end_pos);

// The player sits over the image and needs a focus that survives both a bright
// and a dark scene. The configured color is still the source, but the center
// gets the same soft blend used on other panels: that way the control is
// recognizable without becoming a neon sticker over the movie.
// 1.6 (Roro's photos of 1.6.18 on a Jade account): the player's focus is WHITE
// with dark ink whatever the accent, and so is the progress fill.
#define PLR_INK   0.067f
#define PLR_INK_I 20
static void colorFocusPlayer(float *r, float *g, float *b) {
  float ar = 1.0f, ag = 1.0f, ab = 1.0f, lum, k = 0.74f;
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.97f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static void surfaceFocusPlayer(GfxRect r, float radius, float spring, float a) {
  float fr, fg, fb;
  GfxRect light;
  colorFocusPlayer(&fr, &fg, &fb);
  if (spring > 0.01f) {
    light.x = r.x - r.h * 0.85f; light.y = r.y - r.h * 0.85f;
    light.w = r.w + r.h * 1.7f; light.h = r.h + r.h * 1.7f;
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
             fr, fg, fb, 0.16f * spring * a);
  }
  gfx_color(r, radius, fr, fg, fb, a);
  gfx_rect(r, 0, GFX_GLOW_TOP, radius, 0.20f, 0, 0.5f,
           1, 1, 1, 0.10f * a);
}
// Moment the IMAGE started (not the screen opening: between the two there's the
// source search, which can take seconds). Zero until it happens. The parental
// guide relies on this to appear ONCE, at the start, and disappear.
static Uint32 startImage = 0;
// When the parental guide badges came on screen. See the note in the drawing.
static Uint32 pgSince;
// THE TWO MEDIA VARIABLES. The whole rest of the file reads only from here —
// when the real video comes in, they're what the decoder fills.
static int   withVideo = 0;
static int   pedTracks = 0;
static int   waitingSource = 0;   // opened without URL, waiting for the addon to answer
// Prefetch of the ASS subtitle holding the video (see player_set_source): the
// url that goes to the pipeline when it finishes. "" = none.


static float posSec = 0.0f;
/* All subtitle formats use the same clock exposed by the media backend. */
static double posSubtitle(void) { return withVideo && !scrubbing ? video_pos() : posSec; }
// Credits are skippable too — it's the web's "Skip Outro".
static int pillNext(void);
// The skip slot. While the Up Next card is up it owns the corner, so there is
// no Skip pill. Once it is dismissed ("Watch credits", Back or Down), the
// slot becomes "Next episode" for the rest of the credits: the way back to
// the next episode that 1.5.77 lacked, and what Plex users keep asking for
// ("Skip credits should start the next episode"). `fim` is -1 for it.
static int spanSkippable(double *end_pos) {
  int kind;
  if (posplay_visible()) return 0;
  if (pillNext()) { if (end_pos) *end_pos = -1.0; return 1; }
  return intro_active(posSec, end_pos, &kind);
}
static float durationSec = PLR_DUR_DEFAULT;
// TheIntroDB's ZERO end means "until the end of the media" (intro.c): aiming at
// end+0.25 there would be a jump to the START of the file — the target resolves
// the null.
static double skipDest(double end_pos) { return end_pos > 0.0 ? end_pos + .25 : durationSec; }
static void triggerSkip(double end_pos);

static char lineEp[220];          // "S1, E1 · <short synopsis>", built on open

// TV CHANNEL (type "channel"/"tv"): no progress to save, no next episode, no
// end — and with the GUIDE as context menu (DOWN/blue open the overlay, CH+/-
// change channel).
//
// The item is FROZEN at open, not re-read from the catalog on each call:
// discovery republishes the whole item vector per row (cat_set_all) DURING
// playback, and the swap makes `idx` point to another title — the channel on
// air became "non-channel", Down went back to only waking the interface and the
// overlay never opened. CatItem is only arrays, the copy is safe.
static int     channelSession;
static CatItem itemChannel;
// MINI-PLAYER (PiP): the channel left full screen but stays on air in a corner.
// `wantsMini` is the CH+/- request made inside the PiP: only it keeps the
// thumbnail on channel change — OK on a channel (guide, home) returns to full
// screen.
static int     mini, wantsMini;
// MINI IN THE GUIDE (25/09/2026): the same "mini" session, but the target is
// the guide's 800x450 PREVIEW and not the screen corner, and with no frame, tag
// or hint — whoever punches the surface and draws around it is the guide. It's
// what makes the channel on air go from full screen to the preview (and back)
// WITHOUT reloading: the pipeline is the same, only the rectangle changes. The
// corner PiP still exists outside the guide (channel opened from Home).
static int     miniGuide;
// O TITULO ABERTO E UMA COPIA, NAO UM INDICE.
//
// `idx` e uma posicao no catalogo, e o catalogo e REPUBLICADO durante a sessao
// — sync da conta, remontagem da descoberta, colecoes chegando. Depois de uma
// republicacao a mesma posicao aponta para OUTRO titulo, e tudo que lia
// cat_item(idx) passava a falar dele: a arte e o nome na tela de carregamento,
// o alvo da busca de fontes, e ate a GRAVACAO DE PROGRESSO (que ia para o
// titulo errado). O relato do @rawldon foi o sintoma visivel: ao trocar de
// fonte, a tela de carregamento piscava a arte de um titulo visto antes —
// porque player_open reabria pelo indice velho.
//
// O canal ja tinha exatamente esta protecao (itemChannel / player_mark_channel),
// pelo mesmo motivo. Agora TODO titulo e copiado na abertura e e a copia que
// vale; o indice e re-resolvido pelo IMDb quando alguem precisa dele (ver
// idxCurrent).
static CatItem itemFixed; static int hasFixed;
static const CatItem *item(void) {
  if (channelSession) return &itemChannel;
  if (hasFixed) return &itemFixed;
  return cat_item(idx);
}
// O indice CORRENTE do titulo aberto: re-resolvido pelo IMDb, porque o que foi
// guardado em `idx` pode ter sido deslocado por uma republicacao. Cai em `idx`
// quando o titulo nao esta mais no catalogo (ou nao tem IMDb).
static int idxCurrent(void) {
  if (hasFixed && itemFixed.imdb[0]) {
    int i = cat_index_by_imdb(itemFixed.imdb);
    if (i >= 0) return i;
  }
  return idx;
}
static int ehChannel(void) { return channelSession; }
const char *player_id_channel(void) { return channelSession ? itemChannel.imdb : ""; }
// Marcacao deterministica para quem JA SABE que e canal (o guia): cobre a
// janela em que uma republicacao cai entre o cat_append e o player_open
// — o item no indice ja pode ser outro quando player_open le.
void player_mark_channel(const CatItem *it) {
  if (!it) return;
  channelSession = 1;
  itemChannel = *it;
}
static int epT, epE, pedSources, errorSource, pedNextT, pedNextE, pedNextSource;
// Dentro de player_open: o episodio ainda e o do progresso, nao o que vai
// tocar. Ver a nota la — segura a invalidacao da lista de fontes (#101).
static int openingSession;
static int pedGuide, pedZap;   // pedidos de canal: overlay do guia / CH+/-
// Indice EPG do canal no ar, resolvido uma vez por abertura (-2 = sem grade).
static int epgIdx = -1;
// Diagnostico da janela do cartao de proximo episodio. Zerados a cada episodio
// por player_set_episode: um `static int` dentro da funcao registraria a
// PRIMEIRA reproducao da sessao e ficaria mudo em todas as outras — que e
// justamente quando o relato acontece.
static int credNotified, credEndNotified;
static double credNotifiedEm;
static int introIdx=-1, introT=-1, introE=-1;
static int resumedApplied, resumePct;
static double resumeSec;
static int noResumed;
static void playerSeek(double position) { ass_render_gen(subtitle_gen()); video_fetch(position); }
static ProgLog watchSession;
static Uint32 watchSavedAt;
static int watchPlaying;
static void watchCheckpoint(int force) {
  if (!withVideo || !video_ready() || scrubbing || !watchSession.contentId[0] || ehChannel() || watchSession.profile != profiles_active()) return;
  double pos=video_pos(),dur=video_duration();
  if (pos<1 || (dur>0&&dur<60) || (!resumedApplied&&!noResumed)) return;
  Uint32 now=SDL_GetTicks();
  if (!force&&now-watchSavedAt<5000) return;
  if (fabs(pos-watchSession.posSec)<.05 && fabs(dur-watchSession.durSec)<.05) return;
  watchSession.posSec=pos;watchSession.durSec=dur;watchSession.percent=-1;
  if (prog_write_log_local(&watchSession)) {
    watchSavedAt=now;cat_reapply_progress();sync_dirty_progress();
  }
}

// "Assistir do comeco" (issue #46): trava da sessao, armada por
// player_of_start depois de player_open. Tem de sobreviver as CHAMADAS
// REPETIDAS de player_set_episode — uma delas dispara quando o nome do
// episodio chega tarde (player_update) e reatribuiria resumePct.
int player_index(void) { return idxCurrent(); }
const char *player_line_episode(void) { return lineEp; }
int  player_asked_guide(void) { int v = pedGuide; pedGuide = 0; return v; }
int  player_asked_zap(void)  { int v = pedZap;  pedZap  = 0; return v; }
void player_episode_current(int *t, int *e) { *t = epT; *e = epE; }
// GUEST STARS: the Cast panel lists the show's cast, then a "Guest stars"
// label row (never focused) and the episode's one-off roles (guests.c).
static Guest guests[GUESTS_MAX];
static int nGuests;
static void updateGuests(void) {
  const CatItem *ci = cat_item(idx);
  nGuests = ci && !ehChannel() && epT > 0 && !strcmp(ci->kind, "series")
              ? guests_copy(ci->imdb, epT, epE, guests, GUESTS_MAX) : 0;
}
static int accountGuests(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !ehChannel() && epT > 0 && !strcmp(ci->kind, "series")
       ? guests_copy(ci->imdb, epT, epE, NULL, GUESTS_MAX) : 0;
}
static int castHeader(void) {
  const CatItem *ci = cat_item(idx);
  return nGuests > 0 ? (ci ? ci->nCast : 0) : -1;
}
int player_asked_sources(void) { int p = pedSources; pedSources = 0; return p; }
int player_asked_next_source(void) { int p = pedNextSource; pedNextSource = 0; return p; }
int player_asked_next(int *t,int *e) {
  if(!pedNextT||!pedNextE)return 0;
  if(t)*t=pedNextT;if(e)*e=pedNextE;pedNextT=pedNextE=0;return 1;
}
const CatEp *player_next_episode(void) {
  const CatEp *best=NULL;
  for(int i=0;i<cat_n_episodes(idx);i++) {
    const CatEp *p=cat_episode(idx,i);if(!p)continue;
    if(p->season<epT||(p->season==epT&&p->episode2<=epE))continue;
    if(!best||p->season<best->season||
       (p->season==best->season&&p->episode2<best->episode2))best=p;
  }
  return best;
}
// O MOTIVO DO CARTAO DE ERRO (issue #112). O cartao dizia sempre "Nao foi
// possivel abrir a fonte / Abra Fontes para escolher outra opcao" — e para um
// canal sem fonte nenhuma as duas frases sao falsas: nada foi aberto, e a
// folha de Fontes estaria vazia. No log do #112 (Samsung, id 1647) foram oito
// canais seguidos em "nenhuma fonte serve", e o relato e "tela preta". Com o
// motivo, o cartao diz QUEM respondeu o que ("FrostView TV nao tem fonte para
// este canal agora"). Vazio = as frases genericas. Ja traduzido por quem
// chama; txt_line tenta traduzir de novo, nao acha chave e deixa como esta.
static char errorTitle[160], errorHint[160];
void player_error_source(void) {
  waitingSource = 0; errorSource = 1; visible = 1; is_playing = 0; soBar = 0;
  errorTitle[0] = errorHint[0] = 0;   // erro sem motivo nao herda o do anterior
}
void player_error_source_reason(const char *title_text, const char *hint) {
  player_error_source();
  snprintf(errorTitle, sizeof errorTitle, "%s", title_text ? title_text : "");
  snprintf(errorHint, sizeof errorHint, "%s", hint ? hint : "");
}
// O VIDEO NAO ABRIU. Quase sempre e a fonte; mas quando o hub LS2 negou o
// registro (registros 1720-1774: PERMISSION em toda sessao) nenhuma fonte
// abriria, e "nao foi possivel abrir a fonte" mandava a pessoa trocar de fonte
// a toa. A dica diz "pode": que reiniciar/reinstalar resolve nao foi provado.
static void errorNoVideo(void) {
  if (video_log_denied())
    player_error_source_reason(i18n("The TV didn't let the app use the video player"),
        i18n("Restarting the TV or reinstalling the app may fix it."));
  else player_error_source();
}
// PLAIN-LANGUAGE REASON for a source that failed with no reason from app.c
// (1.6.22, Nuvio-KE 1.1 "plain-language playback errors"). Only what the app
// actually knows: the addon's own "not cached" mark and the TV pipeline's
// error code. Anything else keeps an honest generic sentence.
static void explainError(const char **t, const char **d) {
  const Stream *s = stream_item(stream_current());
  int cod = video_error_code();
  if (s && s->outsideCache) {
    *t = "Your debrid service is still downloading this file";
    *d = "It isn't ready to play yet. Try again in a few minutes, or use another source.";
  } else if (cod == 202) {
    *t = "This source's link no longer leads to the file";
    *d = "Addon links expire after a while. Another source, or Reload in Sources, usually fixes it.";
  } else if (cod == 203) {
    *t = "This source's server sent a web page instead of the video";
    *d = "It refused the request or the link expired. Another source usually works.";
  } else if (cod) {
    *t = "The TV's player couldn't play this file";
    *d = "It may be a format the TV can't play. An MP4 source is usually the safest bet on an LG.";
  } else {
    *t = "This source didn't open";
    *d = "The link may have expired or the server didn't answer in time. Another source usually works.";
  }
}
// Desfaz o de cima quando a fonte que parecia morta volta a entregar. Ver a
// nota no watchdog de canal em app.c.
void player_clear_error_source(void) { if (errorSource) { errorSource = 0; is_playing = 1; } }
// Leitura do estado para o watchdog de canal do app.c: uma fonte ao vivo que
// falhou (ou nao abre no prazo) deve trocar para a proxima da lista sozinha.
int  player_source_failed(void) { return errorSource; }
// O pipeline de video e COMPARTILHADO: o trailer do detalhe toca por ele
// tambem. "O video esta entregando" so desmente o cartao de erro se o video
// que entrega foi aberto POR ESTA SESSAO do player — ver app.c.
int  player_has_video(void) { return withVideo; }
// Arma DEPOIS de player_open + player_set_episode: daqui em diante a
// sessao ignora o ponto salvo, inclusive nas re-chamadas tardias de
// player_set_episode. O progresso gravado NAO e apagado — comecar do
// zero nao desmarca nada (mesma regra do web: startOver so pula o seek).
void player_of_start(void) { noResumed = 1; resumePct = 0; resumeSec = 0; }
static void resetDelaySubtitle(void);
void player_set_episode(int t, int e) {
  const CatItem *c = item();
  int episodePrevT = epT, episodePrevE = epE;
  epT = t; epE = e; lineEp[0] = 0;
  // Guest stars of this episode for the Cast panel, asked ahead so the
  // panel opens complete.
  if (c && !channelSession && t > 0 && e > 0 && !strcmp(c->kind, "series"))
    guests_request(c->imdb, c->tmdb, t, e);
  resumePct = 0;
  resumeSec = 0;
  // !channelSession: canal nao tem retomada, e se o indice ja foi remapeado o
  // "progresso" lido ali seria de outro titulo qualquer.
  if (c && !channelSession && !noResumed && c->progress > 0 && c->progress < 90 &&
      (strcmp(c->kind,"series") || (t==c->season && e==c->episode2))) resumePct=c->progress;
  if (c && !channelSession && !noResumed) {
    char key[96]; ProgLog saved;
    int accountSeason = c->imdbSource[0] && c->seasonSource > 0 && t == c->seasonSource ? 1 : t;
    prog_key(key, sizeof key, c->imdb, accountSeason, e);
    if (prog_by_key(key, &saved) && saved.posSec >= 1 && !prog_done(&saved)) resumeSec = saved.posSec;
    else if (c->posSec >= 1 && c->progress < 90 &&
             (strcmp(c->kind,"series") || (c->season == t && c->episode2 == e))) resumeSec=c->posSec;
  }
  // FILME TAMBEM PEDE MARCADOR, e ate agora nao pedia: esta linha desligava o
  // modulo e voltava. Fazia sentido enquanto a fonte era o api.introdb.app, que
  // e indexado por episodio; o TheIntroDB responde por imdb sozinho e devolve os
  // creditos do filme (ver intro.h). Sem isto, filme so tinha o capitulo do
  // Matroska — e num MP4, nada.
  if (!c) { epT = epE = 0; intro_disable(); seekr_close(); return; }
  if (strcmp(c->kind, "series")) {
    epT = epE = 0;
    watchSession.season=watchSession.episode2=0;
    snprintf(watchSession.videoId,sizeof watchSession.videoId,"%s",watchSession.contentId);
    if (openingSession) seekr_prepare(c->imdb, c->tmdb, 0, 0);
    if (idx != introIdx || introT || introE) {
      introIdx = idx; introT = introE = 0;
      intro_request(c->imdb, 0, 0);
      credNotified = credEndNotified = 0; credNotifiedEm = 0;
    }
    return;
  }
  if (epT < 1) epT = c->season > 0 ? c->season :
                         c->seasonSource > 0 ? c->seasonSource : 1;
  if (c->imdbSource[0] && c->seasonSource > 0 && epT == 1) epT = c->seasonSource;
  if (epE < 1) epE = c->episode2 > 0 ? c->episode2 : 1;
  if (openingSession || epT != episodePrevT || epE != episodePrevE) {
    previewUntil = 0;
    seekr_prepare(cat_id_source(c), c->imdbSource[0] ? 0 : c->tmdb, epT, epE);
  }
  watchSession.season=c->imdbSource[0]&&c->seasonSource>0&&epT==c->seasonSource?1:epT;
  watchSession.episode2=epE;
  snprintf(watchSession.videoId,sizeof watchSession.videoId,"__nuvio_episode__:%d:%d",watchSession.season,epE);
  if(!noResumed) {
    char key[96];ProgLog saved;prog_key(key,sizeof key,c->imdb,watchSession.season,epE);
    if(prog_by_key(key,&saved)&&saved.posSec>=1&&!prog_done(&saved))resumeSec=saved.posSec;
  }
  // O acerto de tempo pertence ao episodio reproduzido. Esta funcao pode ser
  // chamada repetidamente para o MESMO episodio enquanto os dados chegam.
  if (!openingSession && (epT != episodePrevT || epE != episodePrevE)) {
    resetDelaySubtitle();
  }
  // AS FONTES SAO DESTE EPISODIO, E SO DELE — issue #101.
  //
  // A lista de streams.c e uma so, global, e nada a invalidava ao trocar de
  // episodio: descer do E5 para o E6 no carrossel reproduzia a fonte do E5, e
  // a folha de "Fontes" dentro do player listava as do E5. O unico caminho que
  // acertava era o hold-OK no card, que refaz a busca antes de abrir a folha —
  // e por isso o relator (#101) descreveu esse como o jeito de "confirmar".
  //
  // ESTA FUNCAO E O FUNIL: todo caminho que troca de episodio passa por ela
  // (folha de episodios, proximo automatico, card do detalhe, CW). Descartar
  // aqui vale para os quatro de uma vez, em vez de uma guarda por chamador.
  //
  // SO QUANDO A LISTA E DE OUTRO ALVO. A busca que o detalhe ja fez para ESTE
  // episodio continua valendo; jogar fora sempre custaria uma busca a mais (e
  // segundos de tela de carregamento) em toda reproducao que ja estava certa.
  // E esta funcao e re-chamada por quadro enquanto o nome do episodio nao
  // chega (player_update), entao "sempre" seria a cada quadro.
  if (cat_id_source(c)[0]) {
    char target[64];
    snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(c), epT, epE);
    if (!openingSession && stream_n() > 0 && !stream_list_of_target(target))
      stream_invalidate("episode changed");
  }
  // T/E vira S/E em ingles, e a frase montada nao casa com chave nenhuma:
  // i18n vai no FORMATO. Ver lang.h e o issue #12.
  snprintf(lineEp, sizeof lineEp, i18n("S%dE%d"), epT, epE);
  if (epT == c->season && epE == c->episode2 && c->nameEpisode[0])
    snprintf(lineEp, sizeof lineEp, i18n("S%dE%d · %s"), epT, epE, c->nameEpisode);
  for (int i = 0; i < cat_n_episodes(idx); i++) {
    const CatEp *ep = cat_episode(idx, i);
    if (ep && ep->season == epT && ep->episode2 == epE) {
      snprintf(lineEp, sizeof lineEp, i18n("S%dE%d · %s"), epT, epE, ep->name_str);
      break;
    }
  }
  if(idx!=introIdx||epT!=introT||epE!=introE){
    introIdx=idx;introT=epT;introE=epE;intro_request(cat_id_source(c),epT,epE);
    credNotified=credEndNotified=0;credNotifiedEm=0;
  }
}

// --- duracao a partir do texto livre do catalogo -----------------------------
// O campo `meta` e prosa, nao dado: "2023 · 3 h 28 min" num filme e
// "2022 · 3 temporadas" numa serie. Em vez de um parser posicional (que quebra
// no primeiro titulo com formato diferente), procuro apenas os dois pares
// numero+unidade em qualquer lugar da string. Nao achando NENHUM dos dois,
// devolvo 0 e quem chama cai no padrao — que e o caso correto para series.
static float durationOfMeta(const char *meta) {
  if (!meta) return 0.0f;
  float h = 0.0f, m = 0.0f;
  int found = 0;
  for (const char *p = meta; *p; p++) {
    if (*p < '0' || *p > '9') continue;
    float v = 0.0f;
    while (*p >= '0' && *p <= '9') { v = v * 10.0f + (*p - '0'); p++; }
    while (*p == ' ') p++;
    // "min" tem que ser testado ANTES de "m": senao todo "min" vira minuto por
    // acidente do prefixo — o que ate daria certo aqui, mas escondia o bug do
    // dia em que aparecer uma unidade nova comecando com m.
    if (!strncmp(p, "min", 3))    { m = v; found = 1; p += 2; }
    else if (*p == 'h')           { h = v; found = 1; }
    if (!*p) break;
  }
  return found ? (h * 3600.0f + m * 60.0f) : 0.0f;
}

// Corta a sinopse na primeira frase, sem passar de `maxBytes`. O corte respeita
// UTF-8: os titulos do catalogo sao em portugues e cortar no meio de um "ç" ou
// "ã" produz um retangulo vazio na fonte, nao um acento faltando.
static void phraseFirst(char *dst, size_t n, const char *src, size_t maxBytes) {
  if (!src || !*src) { dst[0] = 0; return; }
  if (maxBytes > n - 4) maxBytes = n - 4;
  size_t i = 0, cut = 0;
  for (; src[i] && i < maxBytes; i++)
    if (src[i] == '.') { cut = i; break; }
  if (!cut) {
    cut = i;
    // volta ate o inicio de um caractere (bytes de continuacao sao 10xxxxxx)
    while (cut > 0 && ((unsigned char)src[cut] & 0xC0) == 0x80) cut--;
    while (cut > 0 && src[cut - 1] == ' ') cut--;
  }
  memcpy(dst, src, cut);
  dst[cut] = 0;
  if (src[i] && src[i] != '.') strncat(dst, "\xe2\x80\xa6", n - strlen(dst) - 1);
}

// --- MODOS DE PROPORCAO ------------------------------------------------------
// A porta do web para o nativo. No web o modo mexe em duas coisas do elemento
// <video>: o `object-fit` e um `transform: scale()`. Aqui nao ha elemento — ha
// um plano de hardware posicionado por video_window() — entao os dois viram UMA
// coisa so: o retangulo do plano.
//
// A traducao e literal e nesta ordem, igual ao resolveAspectRender do web:
//   1. o retangulo que o object-fit do modo produziria (contain/cover/fill);
//   2. multiplicado pela escala do modo (resolveAspectScale), em torno do
//      CENTRO da tela — que e o `transform-origin: center center` de la.
// O retangulo aqui e VIRTUAL: ele pode sair da tela, e sair da tela e o que
// significa "recortar". Mas ele NAO e o que se manda ao plano — ver
// applyAspect, que o converte em fonte + destino.
//
// ERRO MEDIDO, e vale ficar escrito porque a leitura do web induz a ele: eu
// mandava este retangulo direto ao ACB, com x/y negativos e tamanho maior que a
// tela. O ACB aceitou as quatro chamadas sem reclamar e o log ficou bonito —
//   [video] janela -144,-81  2208x1242 cheia=0   <- Zoom leve   (1.15)
//   [video] janela -326,-184 2573x1447 cheia=0   <- Zoom cinema (1.34)
//   [video] janela -528,-297 2976x1674 cheia=0   <- Zoom ultra  (1.55)
// — batendo ate o pixel com o resolveAspectRender do web. E a TELA FICOU PRETA
// em todos os tres. Aceitar a chamada nao e exibir: um plano de hardware nao
// descarta o excedente como o compositor do navegador faz com transform:
// scale(), entao retangulo fora do painel nao vira recorte, vira retangulo
// invalido e o plano apaga. So o ORIGINAL mostrava imagem, por ser o unico com
// escala 1. A licao: `resolveAspectScale` era justamente a parte do web que NAO
// se traduz, porque a metade que fazia o recorte no web nem esta no arquivo.
//
// NAO da para conferir isto por captura de tela: durante a reproducao o
// /tmp/nuvio-shot.bmp sai PRETO onde esta o video, porque o plano fica atras da
// superficie GL e o glReadPixels nao o enxerga. E foi essa cegueira que deixou
// o erro passar — o log dizia sucesso, a captura era preta de qualquer jeito, e
// so quem olhou a TV viu. Conferir zoom exige olhar o aparelho.
static int    aspect = PLR_ASP_ORIGINAL;
static Uint32 toastUntil = 0;      // ate quando o aviso de modo fica de pe
// Texto do aviso quando NAO e o modo de proporcao (vazio = rotulo do modo).
// Hoje so o audio nao suportado usa: um aviso por fonte, ver player_update.
static char   toastText[160];
static int    warnedAudio;
static char   dirPrefs[512];

// Rotulos em portugues. Os do web sao "Fit (Original)", "Crop", "Stretch",
// "Slight/Cinema/Ultra Zoom", "Fit Height", "Fit Width" — o resto do app fala
// portugues, entao traduzir aqui e o que mantem a tela coerente.
static const char *ASP_LABEL[PLR_ASP_N] = {
  "Original", "Crop", "Stretch", "Slight zoom",
  "Cinema zoom", "Ultra zoom", "Fit height", "Fit width"
};

const char *player_aspect_label(int mode) {
  if (mode < 0 || mode >= PLR_ASP_N) mode = PLR_ASP_ORIGINAL;
  return ASP_LABEL[mode];
}
int player_aspect(void) { return aspect; }

// Onde o modo escolhido fica gravado. ERA SDL_GetBasePath()+"art" direto — a
// pasta de ARTE (cache de poster/backdrop), nao a de DADOS. No Mac as duas
// convivem no mesmo lugar e ninguem notava; no aparelho de verdade sao
// diretorios diferentes (ver data_start/data_dir), e so o de DADOS e o que
// main.c trata como persistente — e o que settings_dir tambem recebe. Gravar
// legenda/aspecto na pasta errada e o tipo de bug que some ao reabrir o app: a
// TV mata o processo (nunca ha saida limpa), e o que sobrevive e so o que foi
// escrito no diretorio de dados de verdade. ISSUE #42: "Settings are not
// getting saved (player caption settings)".
//
// player_dir() e chamada por main.c com data_dir() (o mesmo valor que
// settings_dir recebe); SDL_GetBasePath()+"art" continua como ultimo recurso
// para quem chama player_open sem ter passado por main.c (testes).
void player_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(dirPrefs, sizeof dirPrefs, "%s", dir);
}
static const char *prefsFile(void) {
  static char path_str[600];
  if (!dirPrefs[0]) {
    char *base = SDL_GetBasePath();
    if (base) { snprintf(dirPrefs, sizeof dirPrefs, "%sart", base); SDL_free(base); }
    else      snprintf(dirPrefs, sizeof dirPrefs, "/tmp/art");
  }
  snprintf(path_str, sizeof path_str, "%s/player.txt", dirPrefs);
  return path_str;
}

// ESTILO DA LEGENDA: preferencia DO APARELHO, como o aspecto — nao vai em
// ajustes.txt, que espelha as chaves de layout do app web. Padrao: Netflix
// Sans Regular, branco, sem fundo, posicao central e sombra projetada.
static VideoSubtitleStyle subStyle = { 100, 0, 0, 5, 2, 0, 0, 0, TXT_FAMILY_NETFLIX };
static void colorSubtitle(int i, int *r, int *g, int *b);
// Speed factor of an external subtitle made for another frame rate (autosync):
// media time = file time * subScale + delay. 1 = same rate.
static double subScale = 1.0;
static int subPieceN;
static double subPieceIni[PLAYER_SUB_MAX_PIECES], subPieceExtra[PLAYER_SUB_MAX_PIECES];
static void resetDelaySubtitle(void) {
  subStyle.delayMs = 0;
  subScale = 1.0;
  subPieceN = 0;
  video_subtitle_style(&subStyle);
}
// Ver player_sub_style_did_play, em player.h: o que a pessoa mexeu vence o que o
// arquivo ASS pede. Persistido junto com o resto — a preferencia nao pode
// valer so ate desligar a TV.
static int subPlayed = PLR_SUB_NOTHING;

static void prefsRead(void) {
  FILE *f = fopen(prefsFile(), "r");
  char key2[64]; int v;
  int hasSize = 0, scaleWeb = 0;
  if (!f) return;
  while (fscanf(f, "%63s %d", key2, &v) == 2) {
    // Valor de outra versao (ou arquivo editado a mao) cai no padrao em vez de
    // indexar fora do vetor de rotulos.
    if (!strcmp(key2, "aspecto") && v >= 0 && v < PLR_ASP_N) aspect = v;
    else if (!strcmp(key2, "leg_tamanho")) {
      /* Migra o arquivo antigo 0..4 sem perder a preferencia do aparelho. */
      static const int old[5]={60,80,120,160,200};
      if(v>=0&&v<=4) { subStyle.size2=old[v]; hasSize=1; }
      else if(v>=50&&v<=200) { subStyle.size2=(v/10)*10; hasSize=1; }
    }
    else if (!strcmp(key2, "leg_escala_web") && v == 1) scaleWeb = 1;
    else if (!strcmp(key2, "leg_cor")     && v >= 0 && v < VIDEO_SUB_NCORES) subStyle.color = v;
    else if (!strcmp(key2, "leg_fundo")   && v >= 0 && v <= 4)  subStyle.bg = v;
    else if (!strcmp(key2, "leg_pos")     && v >= 0 && v <= 7)
      subStyle.pos2 = v == 0 ? -20 : 5 + (v - 3) * 10;
    else if (!strcmp(key2, "leg_pos_v2") && v >= -20 && v <= 50 && v % 5 == 0)
      subStyle.pos2 = v;
    else if (!strcmp(key2, "leg_borda")   && v >= 0 && v <= 2)  subStyle.border = v ? 2 : 0;
    else if (!strcmp(key2, "leg_opacidade") && v >= 0 && v <= 3) subStyle.opacity = v;
    else if (!strcmp(key2, "leg_negrito") && v >= 0 && v <= 1) subStyle.bold_on = v;
    else if (!strcmp(key2, "leg_fonte") && v >= 0 && v < TXT_FAMILY_N) subStyle.source2 = v;
    else if (!strcmp(key2, "leg_tocado")  && v >= 0) subPlayed = v;
  }
  fclose(f);
  // A tabela antiga abria 40 px em 100%; o Enhanced abre 48 px. Conservar o
  // tamanho VISUAL dos ajustes existentes ao passar para a mesma escala web.
  if (hasSize && !scaleWeb) {
    int pct = ((subStyle.size2 * 5 + 3) / 6 + 5) / 10 * 10;
    subStyle.size2 = pct < 50 ? 50 : pct > 200 ? 200 : pct;
  }
}

static void prefsWrite(void) {
  FILE *f = fopen(prefsFile(), "w");
  if (!f) return;
  fprintf(f, "aspecto %d\n", aspect);
  fprintf(f, "leg_tamanho %d\n", subStyle.size2);
  fprintf(f, "leg_escala_web 1\n");
  fprintf(f, "leg_cor %d\n",     subStyle.color);
  fprintf(f, "leg_fundo %d\n",   subStyle.bg);
  fprintf(f, "leg_pos_v2 %d\n",  subStyle.pos2);
  fprintf(f, "leg_borda %d\n",   subStyle.border);
  fprintf(f, "leg_opacidade %d\n", subStyle.opacity);
  fprintf(f, "leg_negrito %d\n", subStyle.bold_on);
  fprintf(f, "leg_fonte %d\n", subStyle.source2);
  fprintf(f, "leg_tocado %d\n", subPlayed);
  fclose(f);
  data_mark_dirty(0);   // IDBFS (Samsung): ver o gravador de settings.c
}

// Lidos pela folha de faixas, que e quem desenha os controles.
VideoSubtitleStyle *player_sub_style(void) { return &subStyle; }
void player_sub_sync_clear(void) {
  subScale = 1.0;
  subPieceN = 0;
  if (subStyle.delayMs) {
    subStyle.delayMs = 0;
    video_subtitle_style(&subStyle);
  }
}
double player_sub_time_file(double posSec) {
  double u = posSec - subStyle.delayMs / 1000.0;
  for (int k = subPieceN - 1; k >= 0; k--)
    if (u >= subPieceIni[k]) return (u - subPieceExtra[k]) / subScale;
  return u / subScale;
}
void player_sub_pieces_set(int n, const double *start, const double *extra) {
  subPieceN = 0;
  for (int k = 0; k < n && k < PLAYER_SUB_MAX_PIECES && start && extra; k++) {
    if (!isfinite(start[k]) || !isfinite(extra[k]) || fabs(extra[k]) > 600) { subPieceN = 0; return; }
    subPieceIni[k] = start[k]; subPieceExtra[k] = extra[k]; subPieceN = k + 1;
  }
}
int player_sub_pieces(double *start, double *extra) {
  for (int k = 0; k < subPieceN; k++) {
    if (start) start[k] = subPieceIni[k];
    if (extra) extra[k] = subPieceExtra[k];
  }
  return subPieceN;
}
void player_sub_scale_set(double scale) {
  subScale = isfinite(scale) && scale > 0.8 && scale < 1.25 ? scale : 1.0;
}
double player_sub_scale(void) { return subScale; }
int player_sub_sync_speech(double posSec, double startSpeech) {
  if (!isfinite(posSec) || !isfinite(startSpeech)) return 0;
  double delay = (posSec - startSpeech * subScale - .3) * 1000.0;
  if (fabs(delay) > 600000) return 0;
  subStyle.delayMs = (int)llround(delay);
  subPieceN = 0;
  player_sub_style_changed();
  return 1;
}
void player_sub_style_changed(void) {
  int r, g, b;
  video_subtitle_style(&subStyle);
  colorSubtitle(subStyle.color, &r, &g, &b);
  ass_render_set_style(subStyle.bold_on, subStyle.border != 0,
                           (r << 16) | (g << 8) | b,
                           subStyle.bg, subStyle.pos2);
  prefsWrite();
}
void player_sub_style_did_play(int fields) {
  if (fields == PLR_SUB_NOTHING) subPlayed = PLR_SUB_NOTHING;
  else subPlayed |= fields;
}
int player_sub_style_played(int field) { return (subPlayed & field) != 0; }

// Proporcao do QUADRO decodificado. Sem videoInfo ainda, 16:9 — que e a
// proporcao de quase todo arquivo entregue, e a suposicao que faz "Original"
// abrir em tela cheia em vez de piscar uma faixa errada por um segundo.
static float aspectFrame(void) {
  int w = video_width(), h = video_height();
  if (w > 0 && h > 0) return (float)w / (float)h;
  return NV_SCREEN_W / NV_SCREEN_H;
}

typedef struct { float x, y, w, h; } PlrRect;
static PlrRect miniDest(void);
// ANIMACAO DA JANELA DE VIDEO entre dois retangulos (tela cheia <-> preview
// do guia). Em degraus espacados, como o recuo do painel de creditos: cada
// degrau e uma mensagem ao pipeline, entao ha PLR_ENC_STEPS delas em
// ~450 ms, e nao uma por quadro. Enquanto anima, applyAspect nao mexe no
// plano — o fim da animacao e quem entrega o destino definitivo.
static int     janActive;
static float   janT;
static Uint32  janEm;
static PlrRect janOf, janTo, janNow;

static PlrRect aspectRect(int mode) {
  const float screen = NV_SCREEN_W / NV_SCREEN_H;
  float q = aspectFrame();
  float bw, bh, sx = 1.0f, sy = 1.0f;
  PlrRect r;
  if (q <= 0.0f) q = screen;

  // 1) o object-fit do modo. Os tres casos sao os do ASPECT_MODE_DEFINITIONS.
  switch (mode) {
    case PLR_ASP_STRETCH:                       // fill
      bw = NV_SCREEN_W; bh = NV_SCREEN_H;
      break;
    case PLR_ASP_CROP:                          // cover
    case PLR_ASP_ZOOM_LIGHT:
    case PLR_ASP_ZOOM_CINEMA:
    case PLR_ASP_FIT_HEIGHT:
      if (q > screen) { bh = NV_SCREEN_H; bw = bh * q; }
      else          { bw = NV_SCREEN_W; bh = bw / q; }
      break;
    default:                                    // contain
      if (q > screen) { bw = NV_SCREEN_W; bh = bw / q; }
      else          { bh = NV_SCREEN_H; bw = bh * q; }
      break;
  }

  // 2) a escala do modo, copiada linha a linha do resolveAspectScale.
  switch (mode) {
    case PLR_ASP_CROP:        sx = sy = (q > screen) ? q / screen : screen / q; break;
    case PLR_ASP_STRETCH:     if (q > screen) sy = q / screen; else sx = screen / q; break;
    case PLR_ASP_ZOOM_LIGHT:   sx = sy = PLR_ZOOM_LIGHT;   break;
    case PLR_ASP_ZOOM_CINEMA: sx = sy = PLR_ZOOM_CINEMA; break;
    case PLR_ASP_ZOOM_ULTRA:  sx = sy = PLR_ZOOM_ULTRA;  break;
    case PLR_ASP_FIT_HEIGHT:  if (q > screen) sx = sy = q / screen; break;
    case PLR_ASP_FIT_WIDTH: if (q < screen) sx = sy = screen / q; break;
    default: break;   // ORIGINAL: contain e nada mais
  }

  r.w = bw * sx;
  r.h = bh * sy;
  r.x = (NV_SCREEN_W - r.w) * 0.5f;
  r.y = (NV_SCREEN_H - r.h) * 0.5f;
  return r;
}

// O retangulo VISIVEL do modo: o retangulo virtual cortado pela tela. E ele que
// o furo do GL segue e que vira o destino do plano.
static PlrRect aspectVisible(int mode) {
  PlrRect r = aspectRect(mode), d;
  d.x = r.x < 0.0f ? 0.0f : r.x;
  d.y = r.y < 0.0f ? 0.0f : r.y;
  d.w = (r.x + r.w > NV_SCREEN_W ? NV_SCREEN_W : r.x + r.w) - d.x;
  d.h = (r.y + r.h > NV_SCREEN_H ? NV_SCREEN_H : r.y + r.h) - d.y;
  if (d.w < 0.0f) d.w = 0.0f;
  if (d.h < 0.0f) d.h = 0.0f;
  return d;
}

// ENCOLHER O VIDEO PARA O PAINEL DE CREDITOS.
//
// Pedido do dono, "que nem o Netflix": quando os creditos comecam, o filme
// recua para um canto e os cartoes ficam FORA da imagem, em vez de por cima
// dela. Aqui isso nao e um transform de CSS — o video e um plano de hardware
// atras da superficie GL, e recuar significa mandar ao ACB um retangulo de
// destino menor (ver a nota extensa em video_window).
//
// NAO ANIMADO POR QUADRO, e essa e a decisao que importa: cada mudanca e uma
// chamada luna ao pipeline, e este arquivo ja registra que mandar quatro
// posicoes seguidas de seek precedeu a morte do pipeline. Sao poucos degraus,
// espacados, e o resultado le como movimento sem transformar um efeito visual
// numa enxurrada de comandos no aparelho.
// 0.52 e 48 nao sao gosto, sao a conta de caber. O painel de relacionados mede
// cabecalho (~40) + 18 + cartaz (318) + rotulo (44) = ~420. Com o video a 52%
// de 1080 e 48 de respiro no topo, ele termina em 609 e sobram 471 ate a
// margem inferior — o painel entra inteiro ABAIXO da imagem, que era o pedido.
// Subir para 0.62 devolve 346 de espaco e os cartoes voltam a cobrir o filme.
#define PLR_ENC_TARGET      0.52f   // fracao da tela que o video ocupa recuado
#define PLR_ENC_TOP      48.0f   // respiro acima do video quando recuado
// Mais degraus e mais curtos que a primeira versao (eram 6 x 70 ms), e com
// CURVA em vez de passo constante: o dono viu e pediu mais fluidez. O custo
// continua sendo uma chamada ao pipeline por degrau, entao a fluidez vem
// principalmente da curva — comecar e terminar devagar esconde a natureza
// discreta do movimento muito melhor que dobrar o numero de chamadas.
#define PLR_ENC_STEPS      12
#define PLR_ENC_MS         38u    // entre um degrau e o seguinte

static float  shrinks = 1.0f;     // 1 = tela cheia
static float  shrinksTarget = 1.0f;
static float  shrinksT;           // 0 = tela cheia, 1 = recuado
static Uint32 shrinksEm;

// Aceleracao e desaceleracao simetricas (smoothstep). Sem ela os degraus sao
// todos do mesmo tamanho e o olho le cada um deles.
static float smoothEnc(float t) {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

// O destino do plano, ja com o recuo aplicado. Ancorado no ALTO: o painel vive
// no rodape, entao o espaco que se abre tem de ser embaixo.
static PlrRect destWithIndent(PlrRect d) {
  float k = shrinks;
  PlrRect o;
  if (k > 0.999f) return d;
  o.w = d.w * k;
  o.h = d.h * k;
  o.x = d.x + (d.w - o.w) * 0.5f;
  o.y = PLR_ENC_TOP;
  if (o.y + o.h > NV_SCREEN_H) o.y = NV_SCREEN_H - o.h;
  if (o.y < 0.0f) o.y = 0.0f;
  return o;
}

// Manda o modo ao plano de hardware. Chamado na abertura, na troca de modo e
// quando o videoInfo chega — antes dele a proporcao do quadro e chute, e o modo
// calculado com o chute estaria errado justamente nos filmes widescreen, que
// sao o motivo de tudo isto existir.
//
// AQUI ESTAVA O ERRO que deixava a tela preta em todo modo com zoom. Eu mandava
// o retangulo VIRTUAL direto ao plano — com x/y negativos e tamanho maior que a
// tela — na suposicao de que o excedente sairia pela borda, como sai no web. No
// web quem descarta o excedente e o compositor do navegador; um plano de
// hardware nao tem esse passo, e retangulo fora do painel nao e recorte, e
// retangulo invalido: o plano apaga. So o ORIGINAL sobrevivia, por ser o unico
// com escala 1.
//
// A conta certa e a INVERSA: o destino nunca sai da tela, e o zoom vira um
// pedaco MENOR da FONTE. O retangulo virtual continua sendo o mesmo do web —
// ele so deixa de ser o que se manda e passa a ser o que se USA PARA CALCULAR
// que fatia do quadro cai dentro da tela.
// Definida abaixo, junto do ciclo de modos: quem aplica precisa dela antes.
static int modeNeedsCrop(int mode);

static void applyAspect(void) {
  PlrRect r, d;
  float qw, qh;
  int sx, sy, sw, sh;
  if (!withVideo) return;
  if (janActive) return;

  // No PiP todo recalculo cai na miniatura — o videoInfo da fonte nova num
  // zap, por exemplo, chega DEPOIS do video_window do canto e sem esta
  // guarda reexpandiria o plano para a tela cheia com a moldura la embaixo.
  if (mini) { PlrRect o = miniDest();
              video_window((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                           (int)(o.w + 0.5f), (int)(o.h + 0.5f));
              return; }

  // VALOR HERDADO. `aspecto` e gravado por aparelho, mas um arquivo copiado —
  // ou um modo que existia numa versao anterior — pode trazer um modo que esta
  // TV nao honra. Cair no ORIGINAL e melhor que esticar a imagem: esticar muda
  // a proporcao das pessoas na tela e ninguem pediu isso.
  if (!video_crop_source() && modeNeedsCrop(aspect))
    aspect = PLR_ASP_ORIGINAL;

  r = aspectRect(aspect);
  d = aspectVisible(aspect);
  if (d.w < 1.0f || d.h < 1.0f || r.w < 1.0f || r.h < 1.0f) return;

  qw = (float)video_width();
  qh = (float)video_height();
  // Sem as dimensoes do quadro nao da para falar em coordenadas de fonte. Cai
  // no caminho antigo, que serve ao caso sem recorte — e o unico em que ele
  // funciona. Assim que o videoInfo chegar, applyAspect roda de novo.
  if (qw < 2.0f || qh < 2.0f) {
    PlrRect o = destWithIndent(d);
    video_window((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                 (int)(o.w + 0.5f), (int)(o.h + 0.5f));
    return;
  }

  // Que fatia do quadro cai dentro do destino: o quadro inteiro mapeia no
  // retangulo virtual `r`, entao a fatia e a regra de tres de `d` dentro de `r`.
  sx = (int)((d.x - r.x) / r.w * qw + 0.5f);
  sy = (int)((d.y - r.y) / r.h * qh + 0.5f);
  sw = (int)(d.w / r.w * qw + 0.5f);
  sh = (int)(d.h / r.h * qh + 0.5f);
  // Par: o escalonador trabalha em 4:2:0 e origem ou tamanho impar em croma da
  // meio pixel de deslocamento de cor na borda do recorte.
  sx &= ~1; sy &= ~1; sw &= ~1; sh &= ~1;
  if (sx < 0) sx = 0;
  if (sy < 0) sy = 0;
  if (sx + sw > (int)qw) sw = (int)qw - sx;
  if (sy + sh > (int)qh) sh = (int)qh - sy;

  // A FONTE sai do `d` inteiro e o DESTINO e o recuado: e o mesmo conteudo,
  // menor. Calcular a fonte a partir do retangulo ja recuado espremeria a
  // imagem, porque o recuo mudaria a regra de tres sem mudar o quadro.
  { PlrRect o = destWithIndent(d);
    video_window_source(sx, sy, sw, sh,
                       (int)(o.x + 0.5f), (int)(o.y + 0.5f),
                       (int)(o.w + 0.5f), (int)(o.h + 0.5f)); }
}

void player_aspect_set(int mode) {
  if (mode < 0 || mode >= PLR_ASP_N) mode = PLR_ASP_ORIGINAL;
  aspect = mode;
  prefsWrite();
  applyAspect();
}

// O MODO PRECISA RECORTAR? Depende do modo E do quadro.
//
// "Fit Width" num filme 2.39:1 cabe na tela inteira e nao recorta nada; no
// mesmo modo com um 4:3 a altura estoura e vira recorte. Por isso a pergunta e
// feita com o retangulo JA calculado, e nao por uma lista de modos.
static int modeNeedsCrop(int mode) {
  PlrRect r = aspectRect(mode);
  return r.x < -0.5f || r.y < -0.5f ||
         r.x + r.w > NV_SCREEN_W + 0.5f || r.y + r.h > NV_SCREEN_H + 0.5f;
}

// ONDE O ALVO NAO RECORTA, O MODO NAO ENTRA NO CICLO.
//
// O Tizen so tem encaixar e esticar (ver a nota em video.h: as tres APIs foram
// testadas na TV). Sem esta guarda o botao oferecia os oito modos, escrevia o
// nome do modo na tela e a imagem ou nao mudava ou esticava — o dono viu isso
// como "escala funcionou mas nao parece estar recortando, parece que ta
// esticando". Oferecer dois modos que fazem o que dizem e melhor que oito em
// que seis mentem.
static int modeAvailable(int mode) {
  if (video_crop_source()) return 1;
  return !modeNeedsCrop(mode);
}

void player_toast(const char *text, unsigned ms) {
  if (!text || !*text) return;
  snprintf(toastText, sizeof toastText, "%s", text);
  toastUntil = SDL_GetTicks() + ms;
}

void player_aspect_cycle(void) {
  int m = aspect, i;
  // No maximo uma volta: se nada mais estiver disponivel, fica onde esta em vez
  // de girar para sempre.
  for (i = 0; i < PLR_ASP_N; i++) {
    m = (m + 1) % PLR_ASP_N;
    if (modeAvailable(m)) break;
  }
  player_aspect_set(m);
  toastText[0] = 0;
  toastUntil = SDL_GetTicks() + PLR_TOAST_MS;
}

// ASPECT RATIO PICKER (Roro, 2026-12-06): the button opens a list instead of
// cycling. The list holds only the modes this target can really draw
// (modeAvailable), in the order of the cycle.
static int aspectList(int *out) {
  int m, n = 0;
  for (m = 0; m < PLR_ASP_N; m++)
    if (m == aspect || modeAvailable(m)) out[n++] = m;
  return n;
}

void player_open(int indexCatalog, const char *url) {
  // O trailer usa o mesmo plano de video (LG) — solta antes de o player
  // carregar a fonte, senao o load novo pisa no mediaId do trailer.
  trailer_close();
  // QUAL E O IDIOMA ORIGINAL DESTE TITULO. A escolha "Original" em Ajustes
  // resolve para isto; sem aviso ela se comporta como "nao trocar de faixa".
  //
  // A ficha e do titulo que a tela de detalhe abriu, que e por onde a
  // reproducao passa. Quem manda tocar direto da home sem abrir o detalhe
  // chega aqui com a ficha vazia — e ai o certo e mesmo nao trocar nada.
  lang_set_original(extras_lang_original());

  int staysMini = wantsMini; wantsMini = 0;
  int n = cat_n(); if (n < 1) n = 1;
  idx = ((indexCatalog % n) + n) % n;
  is_open = 1; leaving = 0; askedQuit = 0; barFocus = 0;
  // Titulo novo: um avanco em curso do anterior mandaria a posicao velha ao
  // pipeline novo assim que o silencio vencesse.
  scrubbing = 0; scrubSteps = 0; scrubWasPlaying = 0;
  previewUntil = 0; previewSec = 0.0f; deltaUntil = 0; seekGrows = 0.0f;
  seekr_close();
  shrinks = 1.0f; shrinksTarget = 0.0f; shrinksT = 0.0f; shrinksEm = 0;
  posplay_close();   // titulo novo, painel do anterior nao vale mais
  pgSince = 0;
  epgIdx = -1;
  // Canal ao vivo nao tem classificacao por titulo: o id "cs:channel:..." nao
  // existe na base parental e o pedido so gastaria uma requisicao.
  { const CatItem *ci = cat_item(idx);
    // A COPIA e feita AQUI, no unico instante em que o indice e sabidamente o
    // do titulo pedido. Ver item().
    if (ci) { itemFixed = *ci; hasFixed = 1; } else hasFixed = 0;
    hero_art_logo_session_start(hasFixed ? &itemFixed : NULL);
    channelSession = ci && (!strcmp(ci->kind, "channel") || !strcmp(ci->kind, "tv"));
    if (channelSession) itemChannel = *ci;
    // So o CH+/- feito dentro do PiP (player_keep_mini) mantem a miniatura
    // na troca — o stream velho segue no ar ate a fonte nova chegar pelo
    // fluxo de sempre. Qualquer outra abertura (OK no guia, filme, serie)
    // volta a tela cheia e para o video do canto.
    if (staysMini && channelSession) { mini = 1; is_open = 0; }
    else if (mini || staysMini) { mini = 0; miniGuide = 0; video_stop(); }
    else miniGuide = 0;
    janActive = 0;
    notifyShellIsOpen(is_open);
    if (ci && ci->imdb[0] && !channelSession) parental_request(ci->imdb);
    // A grade EPG comeca a baixar ja: o banner "agora/a seguir" do OSD e o
    // overlay do guia dependem dela. Idempotente.
    if (channelSession) { epg_start(); guide_load(); } }
  is_playing = 1; visible = 1; anim = 0.0f; entry = 0.0f; soBar = 0; full = 1.0f;
  pedSources = errorSource = pedTracks = pedNextT = pedNextE = pedNextSource = 0; startImage = 0;
  errorTitle[0] = errorHint[0] = 0;
  pedGuide = pedZap = 0;
  resumedApplied=0; noResumed=0;
  button = buttonTransport = PLR_PLAY;
  moreActions = statsVisible = 0;
  panelSide = PNL_NONE; sheetIsOpen = sheetPaused = 0; endSince = 0; endHandled = 0;
  memset(focusB, 0, sizeof focusB);
  posSec = 0.0f;
  lastInput = SDL_GetTicks();
  waitingSource = (url == NULL);
  // Legenda externa e da sessao que acabou, nao desta.
  tracks_restart();
  // O modo de proporcao e do APARELHO, nao da sessao: reler aqui e o que faz
  // "Zoom cinema" continuar valendo no filme seguinte, como no web.
  prefsRead();
  // O atraso e so desta reproducao: nem outro titulo nem outro episodio deve
  // herdar a sincronizacao. O pipeline nativo guarda uma copia do estilo.
  resetDelaySubtitle();
  toastUntil = 0; toastText[0] = 0; warnedAudio = 0;
  withVideo = (url && *url && video_play(url));
  applyAspect();

  const CatItem *c = item();
  float d = c ? durationOfMeta(c->meta) : 0.0f;
  durationSec = d > 1.0f ? d : PLR_DUR_DEFAULT;

  memset(&watchSession,0,sizeof watchSession);watchSession.profile=profiles_active();watchSession.percent=-1;
  watchSavedAt=SDL_GetTicks();watchPlaying=0;
  if(c&&!channelSession) {
    prog_content_id(watchSession.contentId,sizeof watchSession.contentId,c->imdb,NULL,NULL);
    snprintf(watchSession.kind,sizeof watchSession.kind,"%s",c->kind);
    snprintf(watchSession.title_text,sizeof watchSession.title_text,"%s",c->title_text);
    snprintf(watchSession.poster,sizeof watchSession.poster,"%s",c->poster);
    snprintf(watchSession.backdrop,sizeof watchSession.backdrop,"%s",c->backdrop);
    snprintf(watchSession.logo,sizeof watchSession.logo,"%s",c->logo);
  }

  // Identidade do episodio e independente do foco no painel de navegacao.
  //
  // AQUI O EPISODIO AINDA NAO E DEFINITIVO, e por isso esta chamada nao pode
  // descartar a lista de fontes (issue #101): o que entra e o progresso do
  // item ("Continuar assistindo"), e quem abriu diz o episodio de verdade na
  // linha seguinte (episodeOfDetail / cwTocar / player_set_episode em
  // app.c). Sem esta trava, tocar o E6 com o progresso no E5 jogaria fora a
  // busca que o detalhe ja tinha feito para o E6 — correto no resultado, e
  // alguns segundos de "abrindo fonte" cobrados por nada.
  //
  // Nada fica descoberto: app.c confere o dono da lista (stream_list_of_target)
  // antes de reproduzir e refaz a busca se ela for de outro alvo.
  openingSession = 1;
  player_set_episode(c ? c->season : 0, c ? c->episode2 : 0);
  openingSession = 0;
  if (url && *url && !withVideo) errorNoVideo();
}

int player_is_open(void)    { return is_open; }
int player_wants_quit(void) { return askedQuit; }

// SUBTITLE LOOKUP WAITS FOR THE MOVIE HASH (osdbhash.c), at most a few
// seconds: with videoHash/videoSize the subtitle addons can return the files
// made for this exact release, which are already in sync.
#define PLR_HASH_MS 4500u
static int subPedPending;
static char subPedId[96], subPedKind[16], subPedFile[512], subPedHash[64];
static unsigned long long subPedSize;
static Uint32 subPedUntil;
static void requestSubtitles(const char *hash, unsigned long long size) {
  subPedPending = 0;
  addons_fetch_subtitles_source(subPedId, subPedKind, subPedFile, hash, (uint64_t)size);
}
static void subtitlesPending(void) {
  char h[17];
  unsigned long long size = 0;
  int r;
  if (!subPedPending) return;
  r = osdb_hash_ready(h, &size);
  if (r == 1) requestSubtitles(h, size);
  else if (r < 0 || (Sint32)(SDL_GetTicks() - subPedUntil) >= 0) requestSubtitles(subPedHash, subPedSize);
}

static void playSource(const char *url) {
  const Stream *s=stream_item(stream_current());
  const CatItem *c=hasFixed?&itemFixed:cat_item(idxCurrent());
  subPedPending = 0;
  if(c && !ehChannel()) {
    if(epT>0 && epE>0)snprintf(subPedId,sizeof subPedId,"%s:%d:%d",cat_id_source(c),epT,epE);
    else snprintf(subPedId,sizeof subPedId,"%s",cat_id_source(c));
    snprintf(subPedKind,sizeof subPedKind,"%s",epT>0?"series":"movie");
    snprintf(subPedFile,sizeof subPedFile,"%s",s?s->file:"");
    snprintf(subPedHash,sizeof subPedHash,"%s",s?s->videoHash:"");
    subPedSize=s?s->videoSize:0;
    if(s && !s->videoHash[0] && url && (!strncmp(url,"http://",7) || !strncmp(url,"https://",8))) {
      osdb_hash_start(url, s->headers);
      subPedPending = 1; subPedUntil = SDL_GetTicks() + PLR_HASH_MS;
    } else requestSubtitles(subPedHash, subPedSize);
  }
  withVideo = video_play(url);
  if (!withVideo) errorNoVideo();
  // No PiP a fonte nova retoca o mesmo canto — o destino de tela cheia do
  // applyAspect so vale com a tela aberta.
  if (mini) { PlrRect r = miniDest();
              video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                           (int)(r.w + 0.5f), (int)(r.h + 0.5f)); }
  else applyAspect();
}
// So depois do loadCompleted. Antes disso o pipeline ainda nao pos nada no
// plano de hardware, e furar a superficie cedo trocava a arte por um retangulo
// PRETO enquanto o fluxo abria — que era o "clica em reproduzir e fica preto".
void player_set_source(const char *url) {
  if ((!is_open && !mini) || !url || !*url) return;
  waitingSource = 0;
  errorSource = 0;
  playSource(url);
}

// Consome o pedido de abrir a folha de faixas: quem le, zera.
int  player_asked_tracks(void) { int v = pedTracks; pedTracks = 0; return v; }
// The queued title picked in the Up next panel (its IMDb id), once.
int  player_asked_queue(char *imdb, size_t n) {
  if (!pedQueue[0]) return 0;
  snprintf(imdb, n, "%s", pedQueue); pedQueue[0] = 0; return 1;
}

int  player_with_video(void) { return withVideo && video_ready(); }

// Esta abrindo o fluxo: ha video pedido, mas ainda nao ha imagem.
int  player_loading(void) { return waitingSource || (withVideo && !video_ready()); }
int  player_controls_visible(void) { return visible; }
// What BACK does with the controls up. While the source is still loading BACK
// leaves at once instead, so tests that sit in that state call this directly.
static void finishJump(void);
void player_hide_controls(void) {
  if (scrubbing) finishJump();
  barFocus = 0; skipFocus = 0; soBar = 0; visible = 0;
  lastInput = SDL_GetTicks();
}
int   player_focus_in_bar(void) { return barFocus; }
int   player_so_bar(void) { return soBar && visible; }
float player_pos_sec(void) { return posSec; }
double player_pos_subtitle_sec(void) { return posSubtitle(); }

void player_end(void) {
  watchCheckpoint(1);
  previewUntil = 0;
  seekr_close();
  // Salvar ANTES de parar: video_stop descarrega o pipeline e a posicao some
  // junto. Titulo quase no fim conta como visto por inteiro — voltar a um card
  // marcando "2 min restantes" que na verdade acabou e pior que arredondar.
  // CLIPE DE ERRO NAO E PROGRESSO. Em 17/09 o scraper do Debridio caiu e passou
  // a responder 302 para https://static.debridio.com/scraperV2/500.mp4 — um mp4
  // de 26 KB, 1280x720, 30 s e ZERO faixas de audio. Eles tem um clipe por
  // codigo de erro (400/401/403/404/429/500), entao isto nao e um acidente de
  // um provedor so: e como a familia toda avisa que falhou.
  //
  // O webOS carrega esse arquivo sem reclamar — loadCompleted, playing, tudo
  // "No Error" — e o clipe termina em 30 s. O app leu isso como "acabou o
  // episodio" e mandou /scrobble/stop com 100%: TRES episodios do dono foram
  // marcados como assistidos no Trakt de verdade sem ninguem ter visto nada.
  //
  // O limiar e de duracao porque e o unico sinal que chega aqui sem depender do
  // provedor. Dois minutos nao descartam nada que este catalogo toque: filme e
  // episodio de serie. Canal ao vivo ja sai pelo ehChannel() logo abaixo, e a
  // duracao dele nem e comparavel.
  if (withVideo && video_ready() && durationSec > 1.0f && durationSec < 120.0f &&
      !ehChannel()) {
    printf("[player] %.0f s stream: too short to be the title, "
           "progress NOT saved (provider error clip?)\n", durationSec);
    fflush(stdout);
  }
  if (withVideo && video_ready() && video_duration() >= 60.0 && !ehChannel()) {
    // CANAL nao grava progresso: uma transmissao ao vivo nao tem "onde parou" —
    // guardar posSec contra a duracao reserva colocaria "Globo 68%" em
    // Continuar assistindo, que e justamente o que nao pode acontecer.
    // O FIM E O MESMO PARA OS DOIS LADOS DA CASA — issue #100.
    //
    // Era `posSec >= durationSec - 60`: so os ultimos 60 s arredondavam para o
    // fim, e so com o arredondamento o trakt.c manda /scrobble/stop (ele exige
    // >= 90%; abaixo disso vira /scrobble/pause, que nao marca nada). Mas o
    // cartao de "proximo episodio" declara o episodio terminado 120 s antes do
    // fim, ou no marcador de creditos — e num episodio de 18 min isso da 88,9%.
    // Quem aceitava o proximo episodio que o PROPRIO APP ofereceu saia abaixo
    // dos 90% e nada marcava: o relato #100, "tenho de marcar a mao".
    //
    // Agora ha um numero so, e e o do cartao (player_rule_finished). As duas
    // fontes de marcador sao lidas na mesma ordem de offerNext: o capitulo
    // do Matroska descreve ESTA copia, o TheIntroDB descreve o lancamento.
    double cred = video_credits();
    int finished;
    if (cred <= 1.0) cred = intro_credits_sec();
    finished = player_rule_finished(posSec, durationSec, cred);
    float pos = finished ? durationSec : posSec;
    // Pelo indice CORRENTE do titulo, nao pelo guardado: depois de uma
    // republicacao o guardado grava o progresso no titulo errado.
    int would = idxCurrent();
    const CatItem *ci = item();
    home_register_ret(would, pos, durationSec);
    /* Durable progress was saved from the media clock above. */
    // E tambem para o Trakt, que e de onde o "continue assistindo" vem: gravar
    // so aqui deixaria este app discordando dos outros aparelhos do dono.
    if (ci && ci->imdb[0]) {
      char id[64];
      if (epT > 0 && epE > 0) snprintf(id, sizeof id, "%s:%d:%d", cat_id_source(ci), epT, epE);
      else snprintf(id, sizeof id, "%s", cat_id_source(ci));
      trakt_mark(id, pos, durationSec);
      // O CHECK NA LISTA, LOCALMENTE E AGORA — a outra metade do #100.
      //
      // O relato e preciso: "mostra a barra de progresso mas nao fica com o
      // check". Sao dois dados diferentes e o player so escrevia UM. A barra
      // sai de cat_save_progress_ep, logo acima; o check sai de vistoep, e
      // ate aqui NADA no player tocava nesse mapa — ele so era preenchido pela
      // leitura de /shows/<id>/progress/watched, que acontece ao abrir a pagina
      // de detalhe. Ou seja: mesmo com o Trakt aceitando o scrobble, o check so
      // aparecia na visita seguinte.
      //
      // Otimista de proposito, como o gesto manual da folha ja e ("o efeito
      // LOCAL ja aconteceu antes de o fio nascer", episodes.c): a proxima
      // leitura do Trakt corrige se o servidor tiver recusado.
      // CONCLUIU TAMBEM E "VISTO" NO SIMKL E NA CONTA, e so quando concluiu:
      // um episodio largado aos 0,8% gera `[trakt] pause ... 0.8%` (scrobble,
      // "parei aqui") e nao pode virar historico em lugar nenhum. O Trakt fica
      // de fora da mascara porque o scrobble acima ja fecha o visto la. Um
      // pedido por conclusao, e so quando o check local ainda nao existia —
      // rever um episodio ja visto nao reescreve historico.
      if (finished) {
        int dest = watched_dests() & ~WATCHED_TRAKT;
        if (epT > 0 && epE > 0) {
          if (watched_ep_state(cat_id_source(ci), epT, epE) != 1) {
            WatchedPair pair = { (short)epT, (short)epE };
            watched_episodes(cat_id_source(ci), "series", &pair, 1, 1, dest);
          }
        } else if (strcmp(ci->kind, "series")) {
          watched_title(ci->imdb, ci->kind, NULL, 0, 1, dest);
        }
      }
      if (finished && epT > 0 && epE > 0) watched_ep_set(cat_id_source(ci), epT, epE, 1);
      // E para a CONTA. Trakt e conta sao dois destinos diferentes: nem todo
      // usuario liga o Trakt, e o progresso do app oficial vem da conta.
      sync_dirty_progress();
    }
    // A fileira "Continuar assistindo" so era refeita no ciclo completo da
    // descoberta (issue #38): sem isto o titulo terminado ficava nela e o que
    // comecou agora nao entrava ate a proxima volta.
    desc_redo_resume();
  }
  // QUANTO CUSTA CADA PASSO DA SAIDA, e por que isto e uma medida e nao um
  // conserto.
  //
  // O relato e "saio do filme e trava", no Tizen. Duas hipoteses cairam antes
  // de virarem codigo: trakt_mark ja roda em fio proprio e detached (nao
  // bloqueia nada), e o progresso local so mexe em memoria e num arquivo curto.
  // O que sobra no fio do desenho e o desmonte do AVPlay — p.stop() seguido de
  // p.close(), sincronos, e `webapis.avplay` so existe no fio principal, entao
  // nao ha para onde mover.
  //
  // Se esses milissegundos forem milhares, a resposta nao e "tirar do fio
  // principal" (impossivel): e a tela DIZER que esta saindo em vez de parecer
  // travada. Medir antes de escolher.
  { Uint32 t0 = SDL_GetTicks(), tv;
    if (withVideo) video_stop();
    tv = SDL_GetTicks();
    pause_screen_close();
    episodes_close();
    intro_disable(); introIdx=introT=introE=-1;
    // Invalida pedidos da seleção encerrada antes de abrir outra sessão.
    subtitle_engine_reset();
    subtitle_disable();
    printf("[player] exit: video_stop %u ms, rest %u ms\n",
           (unsigned)(tv - t0), (unsigned)(SDL_GetTicks() - tv));
    fflush(stdout); }
  withVideo = 0; waitingSource = 0; is_open = 0; leaving = 0; askedQuit = 0;
  mini = 0; wantsMini = 0; miniGuide = 0; janActive = 0;
  notifyShellIsOpen(0);
  // Os DOIS relogios, e nao so o do primeiro quadro. `pgSince` sobrevivendo ao
  // fechamento faria a proxima reproducao achar que a janela do aviso ja tinha
  // corrido — o aviso simplesmente nao entraria, sem nada no log dizendo por
  // que. Ver a nota no desenho da guia parental.
  startImage = 0; pgSince = 0;
}

// MINI-PLAYER (PiP) DE CANAL AO VIVO.
//
// Sair de um canal para a home nao precisa matar a transmissao: o plano de
// video aceita qualquer retangulo de destino (video_window), entao "sair"
// encolhe o destino para um canto e o desenho fura a superficie ali — o
// decode, que era o custo de verdade, continua exatamente o mesmo, e voltar a
// tela cheia e instantaneo porque o fluxo nunca parou. So canal entra: um
// filme no canto tem progresso, episodio e fim para cuidar; um canal ao vivo
// nao perde nada.
#define PLR_PIP_W  460.0f
#define PLR_PIP_H  259.0f
#define PLR_PIP_X  (NV_SCREEN_W - PLR_PIP_W - 56.0f)
#define PLR_PIP_Y  (NV_SCREEN_H - PLR_PIP_H - 96.0f)

// O destino em miniatura: a caixa e 16:9 e a proporcao do quadro e respeitada
// DENTRO dela — um canal 4:3 letterboxa na caixa em vez de esticar.
static PlrRect miniGuideBox = { 1040.0f, 108.0f, 800.0f, 450.0f };
static PlrRect miniDest(void) {
  PlrRect o = { PLR_PIP_X, PLR_PIP_Y, PLR_PIP_W, PLR_PIP_H };
  if (miniGuide) o = miniGuideBox;
  float vw = (float)video_width(), vh = (float)video_height();
  if (vw > 1.0f && vh > 1.0f) {
    float ca = vw / vh, ba = o.w / o.h;
    if (ca > ba) { float h = o.w / ca; o.y += (o.h - h) * 0.5f; o.h = h; }
    else         { float w = o.h * ca; o.x += (o.w - w) * 0.5f; o.w = w; }
  }
  return o;
}

int  player_minimizable(void) { return channelSession && withVideo; }
int  player_mini_active(void)  { return mini; }
void player_keep_mini(void) { wantsMini = 1; }

void player_minimize(void) {
  PlrRect r;
  if (!player_minimizable()) { player_end(); return; }
  mini = 1; askedQuit = 0; visible = 0;
  pause_screen_close(); episodes_close(); posplay_close();
  r = miniDest();
  video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
               (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}

// Tela cheia "contain" pela proporcao do quadro: o fim da animacao de
// crescer. O modo de proporcao de verdade (zoom, recorte) entra no ultimo
// degrau, por applyAspect.
static PlrRect screenFull(void) {
  PlrRect o = { 0.0f, 0.0f, NV_SCREEN_W, NV_SCREEN_H };
  float q = aspectFrame(), t = NV_SCREEN_W / NV_SCREEN_H;
  if (q > t + 0.01f) { o.h = NV_SCREEN_W / q; o.y = (NV_SCREEN_H - o.h) * 0.5f; }
  else if (q < t - 0.01f) { o.w = NV_SCREEN_H * q; o.x = (NV_SCREEN_W - o.w) * 0.5f; }
  return o;
}
static void windowSend(PlrRect r) {
  video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f), (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}
static void windowAnimate(PlrRect of, PlrRect to) {
  janOf = of; janTo = to; janNow = of; janT = 0.0f; janEm = 0; janActive = 1;
}
// Um degrau por PLR_ENC_MS. Curva ease-out (1-(1-t)^3): parte rapido e
// assenta devagar, que e o que se le como "o video veio para a frente".
static void windowStep(Uint32 now) {
  float k, u;
  if (!janActive || now < janEm) return;
  janT += 1.0f / (float)PLR_ENC_STEPS;
  if (janT > 1.0f) janT = 1.0f;
  u = 1.0f - janT; k = 1.0f - u * u * u;
  janNow.x = janOf.x + (janTo.x - janOf.x) * k;
  janNow.y = janOf.y + (janTo.y - janOf.y) * k;
  janNow.w = janOf.w + (janTo.w - janOf.w) * k;
  janNow.h = janOf.h + (janTo.h - janOf.h) * k;
  janEm = now + PLR_ENC_MS;
  if (janT >= 1.0f) {
    janActive = 0;
    if (mini) windowSend(miniDest());
    else applyAspect();
  } else windowSend(janNow);
}

int player_window_animating(float *x, float *y, float *w, float *h) {
  if (!janActive) return 0;
  if (x) *x = janNow.x;
  if (y) *y = janNow.y;
  if (w) *w = janNow.w;
  if (h) *h = janNow.h;
  return 1;
}

void player_mini_no_guide(float x, float y, float w, float h) {
  PlrRect of = miniDest();
  int wasCorner = mini && !miniGuide;
  miniGuideBox = (PlrRect){ x, y, w, h };
  miniGuide = 1;
  // Um PiP de canto que vira preview do guia desliza do canto ate o preview.
  if (wasCorner && withVideo) windowAnimate(of, miniDest());
}
int  player_mini_no_guide_active(void) { return mini && miniGuide; }

void player_minimize_to_guide(float x, float y, float w, float h) {
  PlrRect of;
  if (!player_minimizable()) { player_end(); return; }
  of = screenFull();
  miniGuideBox = (PlrRect){ x, y, w, h };
  miniGuide = 1;
  mini = 1; askedQuit = 0; visible = 0; is_open = 0; leaving = 0;
  notifyShellIsOpen(0);
  pause_screen_close(); episodes_close(); posplay_close();
  windowAnimate(of, miniDest());
}

void player_restore(void) {
  if (!mini) return;
  if (miniGuide && withVideo) {
    // Do preview do guia para a tela cheia, crescendo, com o MESMO fluxo: nada
    // de video_play, nada de busca de fonte.
    PlrRect of = miniDest();
    miniGuide = 0;
    mini = 0; is_open = 1; leaving = 0; entry = 0.0f;
    visible = 1; soBar = 0; lastInput = SDL_GetTicks();
    notifyShellIsOpen(1);
    windowAnimate(of, screenFull());
    return;
  }
  miniGuide = 0;
  mini = 0; is_open = 1; leaving = 0; entry = 0.0f;
  visible = 1; soBar = 0; lastInput = SDL_GetTicks();
  notifyShellIsOpen(1);
  applyAspect();   // devolve o destino de tela cheia ao plano
}

void player_close_mini(void) {
  if (!mini) return;
  mini = 0; miniGuide = 0; janActive = 0;
  // withVideo pode ja ser 0 (zap em transito: a fonte nova nao chegou) e o
  // stream velho continuaria no ar — parar e seguro mesmo sem pipeline ativo.
  video_stop();
  player_end();
}

// O PiP por cima de qualquer tela: o furo abre a superficie para o plano de
// video, o anel vira moldura e a etiqueta do canal desenha DENTRO do furo —
// o alpha do blend se soma ali, entao a faixa escurece sobre a imagem sem a
// tampar (mesma propriedade que o veu dos controles usa). O destino e
// reenviado so quando muda: cada chamada ao plano e uma mensagem ao ACB, e a
// proporcao real do quadro pode chegar segundos depois da miniatura abrir.
void player_mini_draw(Uint32 now) {
  static float lx = -1.0f, ly, lw, lh;
  PlrRect r; GfxRect f;
  float fr, fg, fb;
  (void)now;
  if (!mini) { lx = -1.0f; return; }
  r = miniDest();
  if (janActive) { lx = r.x; ly = r.y; lw = r.w; lh = r.h; }
  if (r.x != lx || r.y != ly || r.w != lw || r.h != lh) {
    video_window((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                 (int)(r.w + 0.5f), (int)(r.h + 0.5f));
    lx = r.x; ly = r.y; lw = r.w; lh = r.h;
  }
  // No guia quem desenha e o guia (furo no preview, selo, bordas).
  if (miniGuide) return;
  f = (GfxRect){ r.x, r.y, r.w, r.h };
  colorFocusPlayer(&fr, &fg, &fb);
  // Furo com o MESMO raio do anel: sem ele o plano de video e retangular e
  // os cantos do quadro escapam por fora da moldura arredondada.
#if defined(NV_MAC_VIDEO)
  mac_video_draw();
#else
  gfx_hole_radius(f, 0.14f);
#endif
  // Espessura em pixels (gfx_ring): NV_RING_FOCUS / f.w dava 2,25 px num
  // quadro 16:9, porque o anel mede em fracao da ALTURA.
  gfx_ring(f, 0.14f, NV_RING_FOCUS, fr, fg, fb, 0.85f);
  // A etiqueta e UMA linha so dentro do furo: ponto vermelho + AO VIVO +
  // canal + programa do ar, cortada na borda direita do quadro para nomes
  // longos nao vazarem por cima do anel.
  gfx_color((GfxRect){ f.x, f.y + f.h - 50.0f, f.w, 50.0f },
          0.0f, 0.02f, 0.02f, 0.03f, 0.78f);
  { char rot[160];
    TxtLine lv, nm;
    float lx2 = f.x + 16.0f, ly2;
    EpgProg ag;
    snprintf(rot, sizeof rot, "%s", itemChannel.title_text[0] ? itemChannel.title_text
                                                        : i18n("Channel"));
    if (epgIdx >= 0 && epg_now(epgIdx, time(NULL), &ag)) {
      size_t u = strlen(rot);
      snprintf(rot + u, sizeof rot - u, "  \xc2\xb7  %s", ag.title_text);
    }
    lv = txt_line(TXT_MINI, i18n("LIVE"), 255, 120, 120, 255);
    nm = txt_line(TXT_CAPTION, rot, 246, 247, 252, 255);
    ly2 = f.y + f.h - 50.0f + (50.0f - nm.h) * 0.5f;
    gfx_crop(f.x + 1.0f, f.y + f.h - 50.0f, f.w - 2.0f, 49.0f);
    gfx_color((GfxRect){ lx2, ly2 + (nm.h - 10.0f) * 0.5f, 10.0f, 10.0f },
            0.5f, 0.96f, 0.24f, 0.24f, 1.0f);
    lx2 += 18.0f;
    txt_draw_alpha(lv, lx2, ly2 + (nm.h - lv.h) * 0.5f, 1.0f);
    lx2 += lv.w + 14.0f;
    txt_draw_alpha(nm, lx2, ly2, 0.96f);
    gfx_no_crop(); }
  // A dica de teclas mora num pill escuro sob o quadro: texto solto sobre a
  // home se perdia no fundo, e "flutuava" quando a miniatura cobria outra
  // tela.
  { TxtLine l = txt_line(TXT_MINI,
        i18n("Blue: full screen · Back: close"), 205, 208, 216, 255);
    gfx_color((GfxRect){ f.x, PLR_PIP_Y + PLR_PIP_H + 10.0f,
                       l.w + 30.0f, l.h + 14.0f },
            0.14f, 0.02f, 0.02f, 0.03f, 0.72f);
    txt_draw_alpha(l, f.x + 15.0f,
                       PLR_PIP_Y + PLR_PIP_H + 10.0f + 7.0f, 0.9f); }
}

// O ultimo botao da fileira: "Episodios" numa serie, "Relacionados" num filme
// que tenha o que mostrar. Num filme sem relacionado nenhum ele some, em vez de
// ficar la sem fazer nada.
static int controlsVisible(int *out) {
  int n = 0;
  const CatItem *ci = cat_item(idx);
  int hasNext = epT > 0 && player_next_episode();
  out[n++] = PLR_PLAY;
  if (!ehChannel()) {
    out[n++] = PLR_BACK10;
    out[n++] = PLR_ADVANCE10;
    out[n++] = PLR_RESTART;
  }
  if (epT > 0) out[n++] = PLR_EPISODES;
  // Up next: the next episode on a series; on a movie, the watch queue (1.6).
  if (hasNext) out[n++] = PLR_UP_NEXT;
  else if (!ehChannel() && epT <= 0) { int o[QUEUE_MAX]; if (queueOthers(o) > 0) out[n++] = PLR_UP_NEXT; }
  if (!ehChannel() && ci && (ci->nCast > 0 || accountGuests() > 0)) out[n++] = PLR_CAST;
  if (!ehChannel()) out[n++] = PLR_PLAYBACK;
  if (hasNext) out[n++] = PLR_NEXT;
  out[n++] = PLR_SOURCES;
  out[n++] = PLR_ASPECT;
  (void)moreActions;
  return n;
}

// A JANELA DO CARTAO DE PROXIMO EPISODIO.
//
// O marcador de creditos vem de fora (intro.c, dados de terceiro) e as vezes
// esta simplesmente errado: o relato foi "teve alguns que apareceram bem
// antes". Um marcador que dispara com meia hora de episodio pela frente nao e
// credito, e obedece-lo cegamente tira o dono do episodio que ele esta vendo.
//
// SANIDADE PROPORCIONAL COM TETO, e nao so uma fracao.
//
// A primeira versao desta guarda aceitava o marcador com ate 20% do episodio
// pela frente, e 20% de 50 min sao DEZ MINUTOS — o relato depois dela continuou
// sendo "ainda aparece antes do final", e com razao: dez minutos antes do fim
// nao e credito por nenhuma medida. A fracao sozinha erra no episodio longo.
//
// Agora: no maximo 10% do episodio, no maximo 5 minutos, e nunca menos que os
// 2 minutos da regra de baixo (senao a guarda seria mais apertada que o
// fallback e o marcador nunca valeria nada).
//     22 min -> 132 s     50 min -> 300 s     80 min -> 300 s
#define PLR_CRED_FRACTION 0.10
#define PLR_CRED_CEILING_S 300.0
#define PLR_CRED_FLOOR_S 120.0

static double credWindowOf(double durSec) {
  double j = durSec * PLR_CRED_FRACTION;
  if (j > PLR_CRED_CEILING_S) j = PLR_CRED_CEILING_S;
  if (j < PLR_CRED_FLOOR_S) j = PLR_CRED_FLOOR_S;
  return j;
}
static double credWindow(void) { return credWindowOf(durationSec); }

// A REGRA SOZINHA, sem o estado do player e sem log: e o que o teste consegue
// chamar. offerNext() abaixo e ela mais a leitura das duas fontes de
// marcador e as duas linhas de diagnostico.
int player_rule_next(double posSec, double durSec, double cred) {
  if (durSec <= 1.0) return 0;
  if (cred > 1.0 && durSec - cred <= credWindowOf(durSec))
    return posSec >= cred;   // marcador aceito: ele manda, e so ele
  return durSec - posSec <= PLR_CRED_FLOOR_S;
}

// Ver a nota longa em player.h. Aqui so a conta: a mesma regra do cartao, mais
// a folga de 60 s que player_end ja aplicava — ela cobre quem sai por
// cima do fim num titulo sem marcador e com duracao curta demais para os 120 s
// valerem alguma coisa.
int player_rule_finished(double posSec, double durSec, double cred) {
  if (durSec <= 1.0) return 0;
  if (posSec >= durSec - 60.0) return 1;
  return player_rule_next(posSec, durSec, cred);
}

static int offerNext(void) {
  const CatEp *p=player_next_episode();
  if(!p||durationSec<=1)return 0;
  // DUAS FONTES, NESTA ORDEM, e e a mesma ordem do posplay.c: o capitulo do
  // Matroska descreve ESTA copia, o TheIntroDB descreve o lancamento. Esta
  // funcao so olhava o TheIntroDB (por intro_active), entao um episodio em MKV
  // com capitulo de creditos tinha o capitulo ignorado aqui e obedecido no
  // painel de filme — duas leituras diferentes do mesmo arquivo.
  double cred = video_credits();
  if (cred <= 1.0) cred = intro_credits_sec();
  if (cred > 1.0) {
    // SANIDADE: ver a nota de credWindow acima. Marcador que sobra mais que a
    // janela nao e credito, e dado errado — cai na regra de baixo.
    double left2 = durationSec - cred, window = credWindow();
    int accepted = left2 <= window;
    // UMA LINHA POR MARCADOR, e nao por quadro. Os dois lados sao registrados
    // de proposito: so o recusado aparecia no log, e por isso "ainda aparece
    // antes do final" nao tinha como ser medido — nao dava para saber se quem
    // abriu o cartao foi o marcador aceito ou a regra dos 2 minutos com uma
    // duracao errada.
    if (!credNotified || credNotifiedEm != cred) {
      credNotified = 1; credNotifiedEm = cred;
      printf("[posplay] credits %s: start at %.0fs of %.0fs (%.0fs left, window %.0fs)\n",
             accepted ? "accepted" : "REFUSED", cred, (double)durationSec,
             left2, window);
      fflush(stdout);
    }
    // HA MARCADOR ACEITO: ELE MANDA, E SO ELE.
    //
    // Este `return` e o conserto do #34. Antes, um marcador aceito nao impedia
    // a regra dos 2 minutos logo abaixo de rodar primeiro: em todo episodio
    // cujos creditos comecam a MENOS de 120 s do fim — que e a maioria — o
    // cartao subia antes do marcador que existia justamente para segura-lo.
    // O marcador era lido, era aprovado, e nao servia para nada.
    //
    // E a mesma guarda que o filme ganhou na 1.0.35 (posplay.c: "ha marcador e
    // ele ainda nao chegou: NAO cair no plano B"). A serie tinha ficado de
    // fora.
    // 2 = a real credits marker opened the window: the Up Next card may
    // start its countdown right away (posplay.c).
    if (accepted) return player_rule_next(posSec, durationSec, cred) ? 2 : 0;
  }
  // FALLBACK sem dado de ninguem. Se a duracao estiver errada, e ELE quem abre
  // o cartao cedo — por isso a linha abaixo diz de onde veio.
  if (durationSec - posSec <= PLR_CRED_FLOOR_S) {
    if (!credEndNotified) {
      credEndNotified = 1;
      printf("[posplay] last 2 min: pos %.0fs of %.0fs\n",
             (double)posSec, (double)durationSec);
      fflush(stdout);
    }
    return 1;
  }
  return 0;
}

// "Next episode" in the skip slot: a series with a next episode, inside the
// credits (TheIntroDB credits segment or the next-episode window), with the
// Up Next card not on screen.
static int pillNext(void) {
  double endT; int kind = 0;
  if (ehChannel() || epT <= 0 || posplay_visible() || !player_next_episode()) return 0;
  if (intro_active(posSec, &endT, &kind) && kind == INTRO_CREDITS) return 1;
  return offerNext() != 0;
}
// The last minutes of an episode that has a next one: app.c preloads the
// next episode's sources while this is true.
int player_preload_next(void) {
  if (!is_open || leaving || ehChannel() || epT <= 0 || durationSec <= 60.0f ||
      !player_next_episode()) return 0;
  if (durationSec - posSec <= 240.0f) return 1;
  return offerNext() != 0;
}
static void triggerSkip(double end_pos) {
  if (end_pos < 0.0) {
    const CatEp *px = player_next_episode();
    if (px) { pedNextT = px->season; pedNextE = px->episode2; }
    return;
  }
  posSec = (float)skipDest(end_pos);
  if (withVideo) playerSeek(posSec);
}

// Toda tecla acorda os controles, inclusive a que ja executou alguma acao: no
// aparelho nao existe comando que aconteca com a barra escondida sem trazer a
// barra junto — o usuario precisa ver o efeito do que apertou.
static void wake(void) {
  // A Home deixa centenas de linhas rasterizadas no cache de texto. Ao mostrar
  // os controles depois de um tempo de video, solte as que ja nao sao usadas
  // antes de criar as linhas novas do OSD na memoria da TV.
  if (!visible) txt_prune_inactive(120);
  visible = 1; lastInput = SDL_GetTicks();
  pause_screen_defer();
}

// SEEK AMOUNT ("+0:50", "-1:40"). Taps that follow each other while the last
// one is still on screen add up from the same starting point, the way a
// YouTube/Netflix double-tap counter does; the value shown is frozen at the
// chosen position, so it doesn't tick up with playback afterwards.
static void markDelta(float before, float after) {
  Uint32 t = SDL_GetTicks();
  // Summed step by step (not "now minus where we started") so three taps of
  // 10 s read +0:30 even when playback was mid-second.
  if (!deltaUntil || (Sint32)(t - deltaUntil) >= 0) deltaTarget = 0.0f;
  deltaTarget += roundf(after - before);
  deltaUntil = t + PLR_PREVIEW_MS;
}

static const float VEL_OPTIONS[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
#define VEL_N ((int)(sizeof VEL_OPTIONS / sizeof VEL_OPTIONS[0]))
// The watch queue minus the title playing now: what "Up next" offers on a movie.
static int queueOthers(int out[QUEUE_MAX]) {
  const CatItem *ci = cat_item(idx);
  int n = 0;
  for (int i = 0; i < queue_n() && n < QUEUE_MAX; i++) {
    const QueueItem *f = queue_item(i);
    if (f && !(ci && ci->imdb[0] && !strcmp(f->imdb, ci->imdb))) out[n++] = i;
  }
  return n;
}
static int panelSideN(void) {
  const CatItem *ci = cat_item(idx);
  if (panelSide == PNL_QUEUE) { int o[QUEUE_MAX]; return queueOthers(o); }
  if (panelSide == PNL_CAST) return (ci ? ci->nCast : 0) + (nGuests > 0 ? 1 + nGuests : 0);
  if (panelSide == PNL_PLAYBACK) return VEL_N + 2;   // speeds + sleep timer + technical info
  if (panelSide == PNL_ASPECT) { int o[PLR_ASP_N]; return aspectList(o); }
  if (panelSide == PNL_PERSON) return person_n_credits();
  return 0;
}
static void eventPanelSide(SDL_Keycode k) {
  int n;
  updateGuests();
  n = panelSideN();
  // FILMOGRAPHY of a cast member over the video: BACK or LEFT returns to the
  // Cast list, on the face it came from. The credits are information only,
  // so OK does nothing: opening a title would end the episode.
  if (panelSide == PNL_PERSON &&
      (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
       k == SDLK_DELETE || k == SDLK_LEFT)) {
    panelSide = PNL_CAST; panelFocus = personBack; panelTop = 0;
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || k == SDLK_LEFT) { panelSide = PNL_NONE; return; }
  if (k == SDLK_UP && panelFocus > 0) {
    panelFocus--;
    if (panelSide == PNL_CAST && panelFocus == castHeader())
      panelFocus = panelFocus > 0 ? panelFocus - 1 : panelFocus + 1;
  } else if (k == SDLK_DOWN && panelFocus + 1 < n) {
    panelFocus++;
    if (panelSide == PNL_CAST && panelFocus == castHeader() && panelFocus + 1 < n) panelFocus++;
  }
  else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_PLAYBACK) {
    if (panelFocus < VEL_N) video_speed(VEL_OPTIONS[panelFocus]);
    else if (panelFocus == VEL_N) sleep_cycle(SDL_GetTicks());
    else statsVisible = !statsVisible;
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_QUEUE) {
    int o[QUEUE_MAX], m = queueOthers(o);
    const QueueItem *f = panelFocus < m ? queue_item(o[panelFocus]) : NULL;
    if (f) { snprintf(pedQueue, sizeof pedQueue, "%s", f->imdb); panelSide = PNL_NONE; }
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_CAST) {
    // OK on a face opens their filmography, as on the title page.
    const CatItem *ci = cat_item(idx);
    int g = ci && panelFocus > ci->nCast && castHeader() >= 0 ? panelFocus - ci->nCast - 1 : -1;
    long id = 0; const char *nm = "", *ft = "";
    if (g >= 0 && g < nGuests) { id = guests[g].tmdb; nm = guests[g].name_str; ft = guests[g].photo; }
    else if (ci && panelFocus < ci->nCast) {
      id = ci->cast[panelFocus].tmdb; nm = ci->cast[panelFocus].name_str; ft = ci->cast[panelFocus].photo;
    }
    if (id > 0) {
      person_request(id, nm, ft);
      personBack = panelFocus;
      panelSide = PNL_PERSON; panelFocus = panelTop = 0;
    }
  } else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && panelSide == PNL_ASPECT) {
    // Applies at once and keeps the list open, so modes can be compared on
    // the picture; BACK closes it. The check mark is the confirmation, so no
    // toast on top.
    int o[PLR_ASP_N], m = aspectList(o);
    if (panelFocus < m) { player_aspect_set(o[panelFocus]); toastUntil = 0; }
  }
}

// AS DUAS LINHAS DO CANAL no OSD: "AGORA hh:mm–hh:mm · titulo" e "A SEGUIR
// hh:mm · titulo", da grade EPG. Sem grade real o canal se mostra como
// "AO VIVO" — a verdade, em vez de um programa inventado.
static void linesChannel(char *l1, size_t n1, char *l2, size_t n2) {
  time_t nowT = time(NULL);
  EpgProg ag, px;
  struct tm lt;
  if (n1) l1[0] = 0;
  if (n2) l2[0] = 0;
  // item() ja devolve o canal congelado da sessao — o indice no catalogo pode
  // ter sido remapeado por uma republicacao da descoberta.
  if (!itemChannel.title_text[0]) { if (n1) snprintf(l1, n1, "%s", i18n("LIVE")); return; }
  if (epgIdx == -1 && epg_state() == EPG_READY) {
    epgIdx = epg_match(itemChannel.title_text);
    if (epgIdx < 0) epgIdx = -2;
  }
  if (epgIdx >= 0 && epg_now(epgIdx, nowT, &ag)) {
    char h1[8], h2[8];
    localtime_r(&ag.ini, &lt); strftime(h1, sizeof h1, "%H:%M", &lt);
    localtime_r(&ag.end_pos, &lt); strftime(h2, sizeof h2, "%H:%M", &lt);
    snprintf(l1, n1, "%s  %s\xe2\x80\x93%s  \xc2\xb7  %s",
             i18n("NOW"), h1, h2, ag.title_text);
    if (epg_next(epgIdx, nowT, 0, &px)) {
      char h3[8];
      localtime_r(&px.ini, &lt); strftime(h3, sizeof h3, "%H:%M", &lt);
      snprintf(l2, n2, "%s %s  \xc2\xb7  %s", i18n("Up next"), h3, px.title_text);
    }
  } else {
    snprintf(l1, n1, "%s", i18n("LIVE"));
  }
}

// A barra do CANAL mostra o progresso do PROGRAMA no ar, nao do fluxo — um
// ao vivo nao tem fim, e a posSec contra a duracao reserva diria "1h12 de
// 1h54" sobre uma transmissao que nao termina.
static float fracChannel(void) {
  time_t nowT = time(NULL);
  EpgProg ag;
  if (epgIdx >= 0 && epg_now(epgIdx, nowT, &ag) && ag.end_pos > ag.ini)
    return anim_clamp((float)(nowT - ag.ini) / (float)(ag.end_pos - ag.ini),
                      0.0f, 1.0f);
  return 0.0f;
}

static void togglePlaying(void) {
  is_playing = !is_playing;
  if (withVideo) video_pause(!is_playing);
}

static void enableButton(int id) {
  const CatEp *next;
  buttonTransport = id;
  switch (id) {
    case PLR_PLAY: togglePlaying(); break;
    case PLR_BACK10:
    case PLR_ADVANCE10:
      { float before = posSec;
      posSec += id == PLR_BACK10 ? -10.0f : 10.0f;
      if (posSec < 0.0f) posSec = 0.0f;
      if (durationSec > 0.0f && posSec > durationSec - 1.0f) posSec = durationSec - 1.0f;
      markDelta(before, posSec); }
      if (withVideo) playerSeek(posSec);
      break;
    case PLR_UP_NEXT:
      next = epT > 0 ? player_next_episode() : NULL;
      if (next) episodes_open(idx, next->season, next->episode2);
      else { panelSide = PNL_QUEUE; panelFocus = panelTop = 0; }
      break;
    case PLR_CAST:
      updateGuests();
      panelSide = PNL_CAST; panelTop = 0;
      panelFocus = castHeader() == 0 ? 1 : 0;   // no main cast: first guest
      break;
    case PLR_PLAYBACK: panelSide = PNL_PLAYBACK; panelFocus = panelTop = 0; break;
    case PLR_RESTART:
      posSec = 0.0f;
      if (withVideo) playerSeek(0.0);
      break;
    case PLR_NEXT:
      next = player_next_episode();
      if (next) { pedNextT = next->season; pedNextE = next->episode2; }
      break;
    case PLR_EPISODES: episodes_open(idx, epT, epE); break;
    case PLR_CC: pedTracks = 2; break;
    case PLR_AUDIO: pedTracks = 1; break;
    case PLR_SOURCES: pedSources = 1; break;
    case PLR_ASPECT: {
      int o[PLR_ASP_N], m = aspectList(o), j;
      panelSide = PNL_ASPECT; panelFocus = panelTop = 0;
      for (j = 0; j < m; j++) if (o[j] == aspect) panelFocus = j;
      break; }
    case PLR_INFO: statsVisible = !statsVisible; break;
    case PLR_MORE:
      moreActions = !moreActions;
      button = moreActions ? PLR_ASPECT : PLR_MORE;
      break;
    default: break;
  }
  wake();
}

// AVANCO. So vale com os controles em pe: cegamente, seta seria um pulo
// invisivel — com os botoes, quem aperta esta olhando para a barra.
//
// TRES COISAS QUE ESTAVAM ERRADAS AQUI, todas relatadas depois de usar:
//
// 1. Passo fixo de 10 s. Segurando a tecla, chegar ao fim de um filme levava
//    centenas de repeticoes. Agora o passo cresce com a insistencia.
//
// 2. A barra VOLTAVA sozinha para onde estava. A causa nao era o salto: e que
//    player_update reescreve posSec com video_pos() a cada quadro, e o
//    comando ao pipeline e adiado 350 ms de proposito (SEEK_REST_MS, para
//    nao mandar quatro posicoes quando o dono quis uma). No vao entre uma coisa
//    e outra, a posicao real ainda era a antiga e apagava a que o dono acabou
//    de escolher. Enquanto se avanca, quem manda em posSec e o avanco.
//
// 3. Avancar TOCANDO fazia o icone de carga e o painel piscarem: cada salto
//    mexia no pipeline com o video correndo. Agora o video PAUSA ao comecar o
//    avanco e volta a tocar sozinho ao terminar, se estava tocando — e o
//    pipeline recebe UMA posicao, no fim, em vez de uma por toque.
static void jump(int dir) {
  float step = PLR_JUMP_SEC;
  if (!scrubbing) {
    scrubbing = 1;
    scrubSteps = 0;
    scrubWasPlaying = is_playing;
    if (is_playing && withVideo) { video_pause(1); is_playing = 0; }
  }
  scrubSteps++;
  float before = posSec;
  if      (scrubSteps > PLR_JUMP_D3) step = PLR_JUMP_SEC * 12.0f;
  else if (scrubSteps > PLR_JUMP_D2) step = PLR_JUMP_SEC * 6.0f;
  else if (scrubSteps > PLR_JUMP_D1) step = PLR_JUMP_SEC * 3.0f;
  posSec += dir * step;
  posSec = anim_clamp(posSec, 0.0f, durationSec);
  markDelta(before, posSec);
  scrubLast = SDL_GetTicks();
  previewSec = posSec;
  previewUntil = scrubLast + PLR_PREVIEW_MS;
}

// Fim do avanco: manda a posicao escolhida e devolve o estado de antes.
static void finishJump(void) {
  if (!scrubbing) return;
  scrubbing = 0;
  previewSec = posSec;
  previewUntil = SDL_GetTicks() + PLR_PREVIEW_MS;
  if (withVideo) {
    playerSeek(posSec);
    if (scrubWasPlaying) { video_pause(0); is_playing = 1; }
  }
}

void player_event(const SDL_Event *e) {
  // O painel de pos-reproducao come a tecla quando esta no ar; ele e a coisa
  // mais recente na tela e o dono esta olhando para ele. O 2 e o BAIXO: ele
  // dispensa o painel E pede a barra de tempo de volta, que e o gesto que o
  // dono descreveu ("se clicar para baixo ele sobe e mostra o player").
  { int r = posplay_event(e);
    if (r) { if (r == 2) wake(); return; } }
  if (!is_open || leaving || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;

  if (panelSide) { eventPanelSide(k); wake(); return; }
  // 1.6: BACK with the controls up only hides them (DOWN now opens Audio and
  // subtitles, so it can no longer be the hide key). A second BACK leaves.
  if ((k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
       k == SDLK_DELETE) && visible && !soBar && !pause_screen_visible() &&
      !errorSource && !waitingSource) {
    player_hide_controls();
    return;
  }
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    leaving = 1; askedQuit = 1;
    return;
  }
  // THE ERROR CARD'S ONE-PRESS FIX (1.6.22, Nuvio-KE 1.1): OK tries the next
  // source, Up opens all of them. Channels keep their own watchdog.
  if (errorSource && !ehChannel()) {
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      if (stream_n() > 1) pedNextSource = 1; else pedSources = 1;
      return;
    }
    if (k == SDLK_UP) { pedSources = 1; return; }
  }

  // PAINEL DE PAUSA: com ele de pe, a tecla e DELE. Vem antes de tudo o que
  // sobra (inclusive da tecla de proporcao) porque e o que o web faz — la o
  // ramo `if (this.pauseOverlayVisible)` engole o evento inteiro
  // (playerScreen.js:22191). Um painel que cobre a informacao da tela e nao
  // responde ao primeiro toque le como travamento.
  // TECLA FISICA DE PLAY/PAUSE (#109): alterna e poe o foco no Play, em
  // qualquer estado dos controles. Antes a Samsung traduzia Play/Pause em
  // Enter (tools/tizen-shell.html) — com os controles em pe e o foco em
  // Legendas, Audio ou Proporcao, "Pause" abria a folha daquele botao em vez
  // de pausar. Agora a casca manda a tecla Pause do teclado (keyCode 19 ->
  // SDLK_PAUSE) e o C trata como o que e. SDLK_AUDIOPLAY/STOP cobrem o SDL que
  // mapeia teclas de midia (Mac; LG, se o firmware entregar — nao verificado).
  if (k == SDLK_PAUSE || k == SDLK_AUDIOPLAY) {
    togglePlaying(); button = buttonTransport = PLR_PLAY; barFocus = 0; skipFocus = 0;
    wake(); return;
  }
  if (pause_screen_visible()) {
    int r = pause_screen_event(e);
    if (r == PAUSE_SCREEN_RESUME) { togglePlaying(); wake(); return; }
    if (r == PAUSE_SCREEN_CONSUMED) { wake(); return; }
  }

  // CONTROLES ESCONDIDOS: qualquer direcao so acorda a interface. O OK direto
  // pausa/retoma sem navegar nada — e o gesto do aparelho: um toque no centro
  // e o video obedece, sem passos no meio.
  // A TECLA DE PROPORCAO vale sempre, com controles em pe ou escondidos. No web
  // o modo so se troca por um botao dentro de "More Actions" — dois passos com
  // um cursor que aqui nao existe. Numa TV o gesto tem que ser um toque, e o
  // aviso que sobe na troca ja diz em que modo se entrou, entao a tecla nem
  // precisa da interface aberta. O 0 e a tecla livre no controle da LG.
  if (k == SDLK_0 || k == SDLK_KP_0) { player_aspect_cycle(); return; }

  // CANAL AO VIVO: o guia e o controle remoto dele. BAIXO e o botao AZUL abrem
  // o overlay do guia em qualquer estado — controles em pe ou escondidos — e
  // e la que mora "o que esta passando / trocar de canal". CH+/- (scancodes
  // 480/481 do SDL_webOS.h da LG) zapeiam na ordem do guia sem overlay no
  // meio; no Tizen o CH+ ja chega aqui como "s" pela casca (tizen-shell.html).
  if (ehChannel()) {
    int sc = e->key.keysym.scancode;
    if (sc == NV_SCANCODE_CH_UP)   { pedZap = 1;  return; }
    if (sc == NV_SCANCODE_CH_DOWN) { pedZap = -1; return; }
    if (k == SDLK_DOWN || k == SDLK_s || sc == NV_SCANCODE_BLUE) {
      pedGuide = 1; return;
    }
  }

  // QUICK INFO (Roro's pick, 2026-12-07): UP with the controls hidden, the
  // remote's GREEN key or `i` pauses and raises the pause screen at once:
  // title, episode, ratings, synopsis and cast, without leaving the player. OK
  // resumes; any other key gives the controls back. UP over a skip-intro
  // segment keeps going to the Skip button.
  { int sc = e->key.keysym.scancode;
    if (!ehChannel() && !errorSource && !player_loading() && !offerNext() && !posplay_visible() &&
        ((k == SDLK_UP && !visible && !spanSkippable(NULL)) ||
         sc == NV_SCANCODE_GREEN || k == SDLK_i)) {
      if (is_playing) togglePlaying();
      visible = 0; soBar = 0;
      pause_screen_already();
      return;
    } }

  if (!visible) {
    // Tudo que acorda daqui acorda INTEIRO; so a busca abaixo volta a pedir
    // so a barra. Sem isto um soBar de uma busca antiga, ja apagada, ficava
    // valendo para o BAIXO seguinte.
    soBar = 0;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // O proximo episodio NAO e mais tratado aqui: posplay_event roda antes
      // de tudo em player_event e ja consome o OK enquanto o cartao esta no
      // ar. Manter esta linha faria o OK disparar a troca duas vezes.
      { double end_pos;if(spanSkippable(&end_pos)){ triggerSkip(end_pos); return; } }
      // O OK com os controles escondidos e o Play/Pause: os controles sobem
      // com o foco NO PLAY, nao onde ficou da ultima vez (Legendas, Audio,
      // Proporcao). Sem isto o OK seguinte abria aquela folha (#109).
      button = buttonTransport = PLR_PLAY; barFocus = 0;
      togglePlaying(); wake(); return;
    }
    // ESQUERDA/DIREITA ESCONDIDOS SAO BUSCA (#121), o gesto do YouTube e da
    // Netflix: os controles sobem com o foco NA BARRA e o primeiro toque ja
    // anda. Antes so acordavam, com o foco nos botoes, e o toque seguinte
    // trocava de botao — "pressiono para avancar e o foco vai para os botoes".
    // A fileira continua a um BAIXO (ou um OK, #109). Canal ao vivo nao tem
    // para onde buscar: la continua so acordando.
    if ((k == SDLK_LEFT || k == SDLK_RIGHT) && !ehChannel()) {
      wake();
      barFocus = 1; skipFocus = 0; soBar = 1;
      if (anim < 0.05f) full = 0.0f;   // de tudo apagado: o resto nem comeca a subir
      jump(k == SDLK_RIGHT ? 1 : -1);
      return;
    }
    if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT) {
      wake();
      if (spanSkippable(NULL)) { skipFocus = 1; barFocus = 1; }
      else if (k == SDLK_DOWN) barFocus = 0;   // BAIXO revela a fileira
    }
    return;
  }

  // Na busca so com a barra (#128), ESQUERDA/DIREITA seguem buscando sem
  // trazer o resto; qualquer outra tecla traz os controles inteiros e segue
  // valendo pelo caminho de sempre (BAIXO leva a fileira, OK confirma/pausa).
  if (soBar && !(barFocus && (k == SDLK_LEFT || k == SDLK_RIGHT))) soBar = 0;

  // OK no meio de um avanco CONFIRMA o avanco, em vez de alternar play/pausa.
  // Quem aperta o centro com a barra correndo quer parar ali, e alternar o
  // estado deixaria o filme pausado no ponto novo — meio comando executado.
  if (scrubbing && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
    finishJump();
    previewUntil = 0;
    wake();
    return;
  }

  if(k==SDLK_UP || k==SDLK_DOWN || k==SDLK_RETURN || k==SDLK_KP_ENTER || k==SDLK_SPACE) {
    finishJump(); previewUntil=0;
  }

  // CONTROLES EM PE: o foco anda pelos botoes e o OK aperta o botao em foco.
  if (skipFocus) {
    double end_pos;
    if (!spanSkippable(&end_pos)) skipFocus = 0;          // o trecho acabou por baixo do foco
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      triggerSkip(end_pos);
      skipFocus = 0; wake(); return;
    } else if (k == SDLK_DOWN) { skipFocus = 0; wake(); return; }
    else if (k == SDLK_UP) { wake(); return; }
    else { wake(); return; }                         // esquerda/direita: nada ao lado
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    // Na barra o OK pausa/retoma: e o que sobra de util, ja que a barra nao
    // tem acao propria no web.
    if (barFocus) { togglePlaying(); wake(); return; }
    enableButton(button);
    return;
  }
  // CIMA sobe para a BARRA, que no web e um alvo de foco de verdade
  // (`.player-progress-shell.focused` engorda o trilho de 6 para 10px). Sem
  // isso nao havia como adiantar o filme pela barra — so os saltos de 10s dos
  // botoes, que e o defeito que o dono relatou.
  //
  // No Enhanced, CIMA da barra vai aos atalhos do canto direito. A folha so
  // abre com OK em Legendas ou Audio, nunca por um segundo CIMA na barra.
  // 1.6: the bar sits ABOVE the one row. UP from the row reaches the bar
  // (and from there the skip button, when there is one).
  if (k == SDLK_UP) {
    if (!barFocus) { buttonTransport = button; barFocus = 1; }
    else if (spanSkippable(NULL)) skipFocus = 1;
    wake();
    return;
  }
  if (barFocus) {
    // Na barra, ESQUERDA e DIREITA procuram no filme em vez de trocar de botao.
    if (k == SDLK_LEFT)       jump(-1);
    else if (k == SDLK_RIGHT) jump(1);
    else if (k == SDLK_DOWN) {
      barFocus = 0;
      button = buttonTransport;
    }
    wake();
    return;
  }
  // DOWN on the row opens "Audio and subtitles" (the hint under the row says
  // so), straight on the subtitles column, which is the one changed mid-film.
  if (k == SDLK_DOWN) {
    pedTracks = 2;
    wake();
    return;
  }
  // Ações opcionais (próximo episódio e painel Mais) não deixam lacunas no D-pad.
  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    int vis[PLR_NBTNS], n = controlsVisible(vis), pos = 0;
    for (int i = 0; i < n; i++) if (vis[i] == button) { pos = i; break; }
    if (k == SDLK_LEFT && pos > 0) button = vis[pos - 1];
    if (k == SDLK_RIGHT && pos + 1 < n) button = vis[pos + 1];
  }
  wake();
}

void player_update(float dt, Uint32 now) {
  subtitlesPending();
  if (panelSide) lastInput = now;   // a side panel keeps the controls up
  // 1.6: the Audio and subtitles sheet pauses the film while it is open and
  // resumes it on close, if it was playing. The controls step aside under it
  // and come back where they were.
  { int is_open_f = tracks_is_open();
    if (is_open_f && !sheetIsOpen) {
      sheetPaused = is_playing && !scrubbing;
      if (sheetPaused) togglePlaying();
    } else if (!is_open_f && sheetIsOpen) {
      if (sheetPaused && !is_playing && is_open && !leaving) togglePlaying();
      sheetPaused = 0;
      wake();
    }
    sheetIsOpen = is_open_f;
    if (is_open_f) lastInput = now; }
  // AUDIO QUE A TV NAO TOCA (uMS errorCode 200, registro 1545): o video segue
  // mudo, e sem isto a pessoa nao tinha como saber que era a fonte e nao o
  // volume. Um aviso por sessao, 6 s, no lugar do de proporcao.
  if (withVideo && !warnedAudio && video_audio_not_supported()) {
    warnedAudio = 1;
    snprintf(toastText, sizeof toastText, "%s",
             i18n("This TV can't play this source's audio. Switch the source or the audio track."));
    toastUntil = now + 6000;
  }
  windowStep(now);
  // SLEEP TIMER (sleep.c): consumed even with the player closed, so an old
  // timer never pauses the next thing someone starts.
  if (sleep_won(now) && is_open && withVideo) {
    if (is_playing) togglePlaying();
    player_toast(i18n("Sleep timer: video paused"), 6000);
  }
  if (!is_open) {
    return;
  }

  entry = anim_spring(entry, leaving ? 0.0f : 1.0f, dt, NV_SPRING_SCREEN);
  // Marca o primeiro quadro COM IMAGEM. E daqui que a guia parental conta o
  // tempo dela — contar da abertura da tela faria a guia gastar o prazo
  // enquanto o app ainda procurava fonte, e ela sumiria antes de o filme
  // aparecer.
  if (!startImage && withVideo && video_ready()) { startImage = now; wake(); }
  if (leaving && entry < 0.02f) { is_open = 0; leaving = 0; entry = 0.0f; notifyShellIsOpen(0); return; }

  // Havendo pipeline, posicao e duracao vem DELE; o dt so serve para as
  // animacoes. O relogio somado continua existindo para quando nao ha video
  // (no Mac, ou se a fonte falhar): sem ele a barra ficaria parada em zero e a
  // tela mentiria dizendo que nada acontece.
  // O retangulo depende da proporcao do QUADRO, e ela so existe quando o
  // videoInfo chega — segundos depois da abertura. Sem esta releitura o modo
  // ficaria calculado com o chute de 16:9 para sempre, e num arquivo 3840x1606
  // (que e o caso real medido nesta TV) o "Original" cortaria a imagem.
  if (withVideo) {
    static int ultLarg, ultAlt;
    int lw = video_width(), lh = video_height();
    if (lw != ultLarg || lh != ultAlt) { ultLarg = lw; ultAlt = lh; applyAspect(); }
  }

  // RECUO DO VIDEO: alvo pelo painel de creditos, e o caminho ate ele em poucos
  // degraus espacados. `shrinksEm` e o proximo instante permitido — sem ele
  // isto viraria uma chamada ao pipeline por quadro.
  // Series no longer shrink (Roro, 2026-12-07): the Up Next card sits over
  // the full-screen credits, like Max and Disney+. The movie's related row
  // still needs the room.
  { const CatItem *ciE = item();
    int seriesE = ciE && !strcmp(ciE->kind, "series");
    shrinksTarget = (posplay_visible() && withVideo && !seriesE) ? 1.0f : 0.0f; }
  if (shrinksT != shrinksTarget && now >= shrinksEm) {
    float step = 1.0f / (float)PLR_ENC_STEPS;
    if (shrinksT < shrinksTarget) {
      shrinksT += step;
      if (shrinksT > shrinksTarget) shrinksT = shrinksTarget;
    } else {
      shrinksT -= step;
      if (shrinksT < shrinksTarget) shrinksT = shrinksTarget;
    }
    shrinks = 1.0f - (1.0f - PLR_ENC_TARGET) * smoothEnc(shrinksT);
    shrinksEm = now + PLR_ENC_MS;
    applyAspect();
  }

  // Fim do avanco por inatividade: o controle nao manda KEYUP confiavel, entao
  // quem decide que a pessoa soltou e o silencio.
  if (scrubbing && now - scrubLast > PLR_SCRUB_END_MS) finishJump();
  // The bar swells while seeking and for a moment after, then settles back.
  seekGrows = anim_spring(seekGrows,
                         (scrubbing || (deltaUntil && (Sint32)(deltaUntil - now) > 0)) ? 1.0f : 0.0f,
                         dt, NV_SPRING_FOCUS);

  if (withVideo && video_active()) {
    double d = video_duration();
    // AVANCANDO, a posicao e a que o dono escolheu. Ler video_pos() aqui era o
    // que fazia a barra pular de volta a cada repeticao de tecla.
    if (!scrubbing) posSec = (float)video_pos();
    if (d > 1.0) {
      durationSec = (float)d;
      seekr_duration(d);
      if (!scrubbing) seekr_prefetch(posSec);
    }
    if (!resumedApplied && video_ready() && (resumeSec > 0 || d > 1.0 || resumePct <= 0)) {
      resumedApplied=1;
      if (resumeSec > 0) playerSeek(d>1?fmin(resumeSec,d):resumeSec);
      else if(resumePct>0) playerSeek(d*resumePct/100.0);
    }
    is_playing = video_playing();
  } else if (is_playing && !waitingSource && !errorSource) {
    posSec += dt;
    // Canal ao vivo nao "termina": o relogio reserva estourar em ~1h54 nao pode
    // derrubar o estado para pausado com a transmissao ainda no ar.
    if (posSec >= durationSec) { posSec = durationSec; if (!ehChannel()) is_playing = 0; }
  }

  if(withVideo&&video_ready()){int playing=video_playing();watchCheckpoint(watchPlaying&&!playing);watchPlaying=playing;}

  // PÓS-REPRODUÇÃO: o proximo episodio ou os relacionados, no fim do titulo.
  { const CatItem *ci = item();
    int eSeries = ci && !strcmp(ci->kind, "series");
    // Canal ao vivo nao tem "fim": sem a guarda, o relogio reserva cruzaria os
    // 90% em ~1h42 de exibicao e abriria o painel de relacionados no meio da
    // programacao.
    if (!ehChannel())
      posplay_update(dt, now, posSec, durationSec, eSeries, idx,
                        eSeries ? offerNext() : 0); }
  // END OF STREAM, whatever the end panel did (Roro, 1.5.35: "when an episode
  // ended nothing happened, it was stuck on the player"). 3 s after the stream
  // ends the player moves on by itself: the next episode when autoplay is on
  // and there is one, otherwise it leaves. A movie's related-titles panel is a
  // choice screen and stays; the queue hand-over is app.c's, at the end itself.
  { const CatItem *ci = item();
    int eSeries = ci && !strcmp(ci->kind, "series");
    int end_pos = withVideo && video_ready() && video_finished() && !leaving && !ehChannel() &&
              !waitingSource && !errorSource;
    if (!end_pos) { endSince = 0; endHandled = 0; }
    else if (!endHandled) {
      if (!endSince) endSince = now ? now : 1;
      // The Up Next card on the ended stream runs its own short countdown
      // (or waits on "Still watching?"); with autoplay off it is only an
      // offer, and the player leaves as before.
      else if (now - endSince > 3000 &&
               !(posplay_visible() && (!eSeries || settings_next_auto()))) {
        const CatEp *px = eSeries && settings_next_auto() && !sleep_end_episode()
                          ? player_next_episode() : NULL;
        endHandled = 1;
        if (px) {
          printf("[player] end of stream: next episode S%dE%d\n", px->season, px->episode2);
          pedNextT = px->season; pedNextE = px->episode2;
        } else {
          printf("[player] end of stream: leaving the player\n");
          leaving = 1; askedQuit = 1;
        }
        fflush(stdout);
      }
    } }
  // Com o painel no ar os controles nao somem: eles sao a saida do dono.
  if (posplay_visible()) lastInput = now;

  // Pausado, os controles ficam. Sumir com eles deixaria o usuario diante de um
  // quadro parado sem nenhuma pista de que foi ele quem pausou.
  if (visible && is_playing && !player_loading() && !episodes_is_open() &&
      !stream_sheet_is_open() && !tracks_is_open() && now - lastInput > PLR_HIDES_MS) visible = 0;
  if (epT > 0 && !strstr(lineEp, " · ")) player_set_episode(epT, epE);

  // PAINEL DE PAUSA. A condicao e a traducao de canShowPauseOverlay
  // (playerScreen.js:7299): pausado, com imagem na tela, sem nenhuma folha
  // aberta por cima. `!player_loading()` cobre o `loadingVisible` do web e
  // `!offerNext()` cobre o cartao de proximo episodio (:8241) — os dois sao
  // convites a uma acao, e um painel informativo nao pode competir com eles.
  //
  // `!posplay_visible()` nao vem do web: la o pos-reproducao e outra tela. Aqui
  // os dois sao faixa inferior, o pos-reproducao desenha DEPOIS (mais abaixo
  // nesta funcao) e cobriria a ficha. Pausar no fim de um episodio e comum
  // justamente porque a contagem esta correndo — sem esta linha o painel
  // subiria invisivel, atras dela.
  pause_screen_update(dt, now,
                   // `!scrubbing`: durante o avanco o video fica pausado por
                   // conta do player, e nao porque o dono parou para olhar. Sem
                   // esta condicao o painel subia sozinho no meio de um avanco
                   // longo — o "componente que aparece quando ta pausado
                   // piscando" do relato.
                   !is_playing && !scrubbing && !leaving && !errorSource &&
                   !player_loading() &&
                   !episodes_is_open() && !stream_sheet_is_open() &&
                   !tracks_is_open() && !offerNext() && !posplay_visible(),
                   idx, lineEp);
  // Com o painel de pe os controles SAEM de cena. Este ponto ja foi das duas
  // formas: com os controles visiveis o dono achou pior e pediu de volta o
  // comportamento original, com o painel ocupando o rodape sozinho, so que
  // ancorado mais abaixo — onde a barra ficaria. Um lugar, um conteudo.
  if (pause_screen_visible()) visible = 0;
  // O painel de pos-reproducao tambem toma o rodape para si. BAIXO devolve os
  // controles (posplay_event responde 2), que e a saida documentada.
  if (posplay_visible()) visible = 0;

  anim = anim_spring(anim, visible && !sheetIsOpen ? 1.0f : 0.0f, dt,
                   visible ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  // Com os controles apagando, `cheio` NAO volta a 1: o resto nao pode
  // reaparecer no meio do fade-out da barra. Ele so sobe quando alguem pediu
  // os controles inteiros com eles em pe.
  if (visible || soBar)
    full = anim_spring(full, soBar ? 0.0f : 1.0f, dt,
                      soBar ? NV_SPRING_BLUR : NV_SPRING_FOCUS);
  for (int i = 0; i < PLR_NBTNS; i++) {
    float target = (visible && button == i) ? 1.0f : 0.0f;
    focusB[i] = anim_spring(focusB[i], target, dt,
                         target > focusB[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  { float target = (visible && !sheetIsOpen && settings_subtitle_up()) ? subUpTarget : 0.0f;
    subUpA = anim_spring(subUpA, target, dt,
                         target > subUpA ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    if (subUpA < 0.25f && target <= 0.0f) subUpA = 0.0f; }
}

// hh:mm:ss so quando passa de uma hora — "0:03:12" num episodio curto le como
// erro de formatacao, nao como tempo.
static void fmtTime(char *b, size_t n, float sec, int negative) {
  if (sec < 0.0f) sec = 0.0f;
  int t = (int)(sec + 0.5f);
  int h = t / 3600, m = (t / 60) % 60, s = t % 60;
  const char *signal_ = negative ? "-" : "";
  if (h > 0) snprintf(b, n, "%s%d:%02d:%02d", signal_, h, m, s);
  else       snprintf(b, n, "%s%d:%02d", signal_, m, s);
}

// --- icones -----------------------------------------------------------------
// ARQUIVOS DE VERDADE, de art/icones (os .svg do app web rasterizados a 128px).
// Antes cada glifo era montado com as primitivas — o play de um triangulo, a
// pausa de dois retangulos, a legenda de barras, o aspecto de quatro linhas de
// 3px — e cada um era uma aproximacao do original.
//
// A cor continua vindo daqui: gfx_icon desenha com GFX_BRAND, que tira a forma
// do ALPHA do arquivo, entao o mesmo PNG serve escuro sobre o circulo branco do
// foco e claro sobre o circulo translucido.
//
static void iconFile(float cx, float cy, float a, float lum,
                         const char *name_str, float size) {
  GfxRect r = { cx - size * 0.5f, cy - size * 0.5f, size, size };
  gfx_icon(r, name_str, lum, lum, lum, a * 0.94f);
}

static void iconPlayPause(float cx, float cy, float a, int pause_, float lum) {
  iconFile(cx, cy, a, lum, pause_ ? "plr_pause_fill" : "plr_play_fill", 26.0f);
}

static void iconSubtitles(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "legenda", PLR_ICON_H);
}

static void iconAudio(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "audio", PLR_ICON_H);
}

static void iconAspect(float cx, float cy, float a, float lum) {
  iconFile(cx, cy, a, lum, "aspecto", PLR_ICON_H);
}

static const char *labelButton(int id) {
  switch (id) {
    case PLR_PLAY:       return is_playing ? i18n("Pause") : i18n("Reproduzir");
    case PLR_BACK10:   return i18n("Back 10 s");
    case PLR_ADVANCE10:  return i18n("Forward 10 s");
    case PLR_RESTART:    return i18n("Restart");
    case PLR_EPISODES:  return i18n("Episodes");
    case PLR_UP_NEXT:    return i18n("Up next");
    case PLR_CAST:     return i18n("Cast");
    case PLR_PLAYBACK: return i18n("Playback");
    case PLR_NEXT:       return i18n("Next episode");
    case PLR_SOURCES:     return i18n("Sources");
    case PLR_ASPECT:    return i18n("Aspect ratio");
    default:             return "";
  }
}
// Lucide drawings (deploy/app/art/icones/lucide-player), the same family the
// 1.6 row uses.
static const char *iconButton(int id) {
  switch (id) {
    case PLR_BACK10:   return "plr_back10";
    case PLR_ADVANCE10:  return "plr_fwd10";
    case PLR_RESTART:    return "plr_skip-back";
    case PLR_EPISODES:  return "plr_copy";
    case PLR_UP_NEXT:    return "plr_list-video";
    case PLR_CAST:     return "plr_users";
    case PLR_PLAYBACK: return "plr_sliders-horizontal";
    case PLR_NEXT:       return "plr_skip-forward";
    case PLR_SOURCES:     return "plr_cloud";
    case PLR_ASPECT:    return "plr_ratio";
    default:             return "";
  }
}

// FORMAT PILLS under the title, as in 1.6 ("4K", "HDR10", "🔈 Russian · Atmos
// 5.1"). They come from the STREAM, not from a constant: a badge that lies
// (Dolby Vision over an HDR10 pipeline, Atmos over stereo) is worse than none,
// because it is what the owner trusts to know they got the good version.
// Returns the count; *audioIdx gets the index of the audio pill or -1.
static int buildBadges(const char *badges[4], char res[16], char audio[64], int *audioIdx) {
  int n = 0;
  const VideoTrack *fa;
  res[0] = audio[0] = 0; *audioIdx = -1;
  if (video_width() >= 3840)      snprintf(res, 16, "4K");
  else if (video_width() >= 1900) snprintf(res, 16, "1080p");
  else if (video_width() >= 1270) snprintf(res, 16, "720p");
  if (res[0]) badges[n++] = res;
  // "Dolby Vision" only when the PIPELINE returned it: measured on this TV, a
  // MKV the addon announced as DV comes back HDR10.
  if (video_has_dolby_vision())               badges[n++] = "Dolby Vision";
  else if (!strcasecmp(video_hdr(), "HDR10")) badges[n++] = "HDR10";
#ifdef __EMSCRIPTEN__
  else {
    const Stream *source2 = stream_item(stream_current());
    const char *hdr = source2 ? badges_source_hdr(source2->badges) : NULL;
    if (hdr) badges[n++] = hdr;
  }
#endif
  // The playing audio track's own label ("Russian · Atmos 5.1").
  fa = video_n_audio() > 0 ? video_audio(video_audio_current()) : NULL;
  if (fa && fa->label2[0]) snprintf(audio, 64, "%s", fa->label2);
  else if (video_has_atmos()) snprintf(audio, 64, "Dolby Atmos");
  if (audio[0]) { *audioIdx = n; badges[n++] = audio; }
  return n;
}

static void drawBadges(float x, float yBase, float ac) {
  const char *badges[4]; char res[16], audio[64];
  int would, n = buildBadges(badges, res, audio, &would);
  for (int i = 0; i < n; i++) {
    TxtLine l = txt_line(TXT_PG_END, badges[i], 240, 241, 245, 255);
    float icon = i == would ? 24.0f : 0.0f, h = 42.0f;
    GfxRect r = { x, yBase - h, l.w + 28.0f + (icon > 0 ? icon + 6.0f : 0.0f), h };
    gfx_color(r, 0.5f, 0.10f, 0.11f, 0.13f, 0.55f * ac);
    gfx_ring(r, 0.5f, 1.5f, 1, 1, 1, 0.22f * ac);
    if (icon > 0)
      gfx_icon((GfxRect){ r.x + 12.0f, r.y + (h - icon) * 0.5f, icon, icon }, "plr_speaker", .94f, .94f, .96f, ac);
    txt_draw_alpha(l, r.x + 14.0f + (icon > 0 ? icon + 6.0f : 0.0f), r.y + (h - l.h) * 0.5f, ac);
    x += r.w + 10.0f;
  }
}

// SIDE PANEL (cast / playback): frosted glass on the right, over the video,
// like 1.6's sheets. UP/DOWN walk it, OK picks, BACK or LEFT close it.
//
// Smaller since 2026-12-06 (Roro: "many elements of the UI are too big"):
// 460 wide instead of 574, 76 px rows instead of 104, and the panel is only
// as tall as its list, anchored to the same bottom edge, so a short list no
// longer covers the clock.
#define PNL_W  460.0f
#define PNL_X (NV_SCREEN_W - 56.0f - PNL_W)
#define PNL_BASE 856.0f   // bottom edge, above the control row
#define PNL_HMAX 740.0f
#define PNL_CAB   84.0f   // header band
#define PNL_FOOTER 56.0f  // key hint band
#define PNL_LINE 76.0f
// FILMOGRAPHY over the video (Roro, 2026-12-08): OK on a face in Cast opens
// this wider sheet in the same place: the person's photo, name and field,
// then their best-known titles as poster rows ("2009 · Claire Dunphy").
// Same data and order as the title page's person screen (person.c).
#define PES_PW    640.0f
#define PES_PX   (NV_SCREEN_W - 56.0f - PES_PW)
#define PES_PCAB  132.0f
#define PES_PLIN  104.0f
static void drawPanelPerson(float a) {
  int n = person_n_credits(), vis = (int)((PNL_HMAX - PES_PCAB - PNL_FOOTER) / PES_PLIN);
  int lines = n > 0 ? (n < vis ? n : vis) : 1;
  float pH = PES_PCAB + PNL_FOOTER + (float)lines * PES_PLIN + 8.0f;
  float pY = PNL_BASE - pH, y;
  GfxRect r = { PES_PX, pY, PES_PW, pH };
  if (panelFocus >= n) panelFocus = n > 0 ? n - 1 : 0;
  if (panelFocus < panelTop) panelTop = panelFocus;
  if (panelFocus >= panelTop + vis) panelTop = panelFocus - vis + 1;
  gfx_color(r, 24.0f / r.w, 0.06f, 0.065f, 0.075f, 0.80f * a);
  gfx_color(r, 24.0f / r.w, 0.80f, 0.82f, 0.88f, 0.10f * a);
  gfx_ring(r, 24.0f / r.w, 1.5f, 1, 1, 1, 0.20f * a);

  { const char *ft = person_photo();
    GfxRect av = { PES_PX + 28.0f, pY + 24.0f, 84.0f, 84.0f };
    GLuint t = ft[0] ? tex_get_larg(ft, av.w) : 0;
    char sub[96];
    if (t) {
      gfx_tex_aspect_current = tex_aspect(ft);
      gfx_rect(av, t, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(av, 0.5f, 0.2f, 0.21f, 0.24f, a);
      gfx_icon((GfxRect){ av.x + 24.0f, av.y + 24.0f, 36.0f, 36.0f }, "plr_users", 0.8f, 0.8f, 0.84f, a);
    }
    snprintf(sub, sizeof sub, "%s%s%s", i18n("Filmography"),
             person_area()[0] ? "  \xc2\xb7  " : "", person_area()[0] ? i18n(person_area()) : "");
    { TxtLine nm = txt_line_cut(TXT_CALLOUT, person_name(), 246, 246, 248, 255,
                                    PES_PW - av.w - 84.0f);
      TxtLine sb = txt_line(TXT_CAPTION, sub, 190, 192, 198, 255);
      float ty = av.y + (av.h - nm.h - 6.0f - sb.h) * 0.5f;
      txt_draw_alpha(nm, av.x + av.w + 22.0f, ty, a);
      txt_draw_alpha(sb, av.x + av.w + 22.0f, ty + nm.h + 6.0f, a); } }

  y = pY + PES_PCAB;
  if (n == 0) {
    int st = person_state();
    TxtLine l = txt_line(TXT_BODY, st == 0 ? "Loading filmography…"
                                     : st < 0 ? "Could not load the filmography."
                                              : "No titles found.",
                           190, 192, 198, 255);
    txt_draw_alpha(l, PES_PX + 28.0f, y + (PES_PLIN - l.h) * 0.5f, a);
  }
  for (int i = panelTop; i < n && i < panelTop + vis; i++, y += PES_PLIN) {
    int sel = i == panelFocus, ink = sel ? (int)(PLR_INK * 255.0f) : 240;
    GfxRect lin = { PES_PX + 14.0f, y, PES_PW - 28.0f, PES_PLIN - 8.0f };
    const char *po = person_credit_poster(i);
    GfxRect pr = { lin.x + 12.0f, lin.y + 6.0f, (lin.h - 12.0f) * 2.0f / 3.0f, lin.h - 12.0f };
    GLuint t2 = po[0] ? tex_get_larg(po, pr.w) : 0;
    char sub[120];
    if (sel) gfx_color(lin, 0.15f, 1, 1, 1, 0.95f * a);
    if (t2) {
      gfx_tex_aspect_current = tex_aspect(po);
      gfx_rect(pr, t2, GFX_SNAP, 0, 0, 0, 0.0f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(pr, 8.0f / pr.w, 0.2f, 0.21f, 0.24f, a);
      gfx_icon((GfxRect){ pr.x + (pr.w - 26.0f) * 0.5f, pr.y + (pr.h - 26.0f) * 0.5f, 26.0f, 26.0f },
                "plr_list-video", 0.8f, 0.8f, 0.84f, a);
    }
    { const char *year = person_credit_year(i), *pap = person_credit_role(i);
      const char *kind = !strcmp(person_credit_kind(i), "tv") ? i18n("TV Show") : i18n("Filme");
      snprintf(sub, sizeof sub, "%s%s%s%s%s", year, year[0] ? "  \xc2\xb7  " : "", kind,
               pap[0] ? "  \xc2\xb7  " : "", pap); }
    { TxtLine nm = txt_line_cut(TXT_BODY, person_credit_title(i), ink, ink, ink, 255,
                                    lin.w - pr.w - 48.0f);
      TxtLine sb = txt_line_cut(TXT_CAPTION, sub, sel ? ink : 190, sel ? ink : 192,
                                    sel ? ink : 198, 255, lin.w - pr.w - 48.0f);
      float ty = lin.y + (lin.h - nm.h - 4.0f - sb.h) * 0.5f;
      txt_draw_alpha(nm, pr.x + pr.w + 20.0f, ty, a);
      txt_draw_alpha(sb, pr.x + pr.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
  }
  { TxtLine d = txt_line(TXT_CAPTION2, "Back   Cast", 190, 192, 198, 255);
    txt_draw_alpha(d, PES_PX + 28.0f, pY + pH - 40.0f, a); }
}

static void drawPanelSide(float a) {
  const CatItem *ci = cat_item(idx);
  int n = (updateGuests(), panelSideN()), vis = (int)((PNL_HMAX - PNL_CAB - PNL_FOOTER) / PNL_LINE);
  float ar, ag, ab, y;
  float pH = PNL_CAB + PNL_FOOTER + (float)(n < vis ? n : vis) * PNL_LINE + 8.0f;
  float pY = PNL_BASE - pH;
  GfxRect r = { PNL_X, pY, PNL_W, pH };
  if (panelSide == PNL_PERSON) { drawPanelPerson(a); return; }
  if (!panelSide || n <= 0) return;
  ar = ag = ab = 1.0f;   // white focus, as in the row
  if (panelFocus < panelTop) panelTop = panelFocus;
  if (panelFocus >= panelTop + vis) panelTop = panelFocus - vis + 1;
  gfx_color(r, 24.0f / r.w, 0.06f, 0.065f, 0.075f, 0.72f * a);
  gfx_color(r, 24.0f / r.w, 0.80f, 0.82f, 0.88f, 0.10f * a);
  gfx_ring(r, 24.0f / r.w, 1.5f, 1, 1, 1, 0.20f * a);
  { TxtLine t = txt_line(TXT_CALLOUT, panelSide == PNL_CAST ? i18n("Cast")
                                         : panelSide == PNL_QUEUE ? i18n("Up next")
                                         : panelSide == PNL_ASPECT ? i18n("Aspect ratio")
                                                                 : i18n("Playback"),
                           246, 246, 248, 255);
    txt_draw_alpha(t, PNL_X + 28.0f, pY + 26.0f, a); }
  y = pY + PNL_CAB;
  for (int i = panelTop; i < n && i < panelTop + vis; i++, y += PNL_LINE) {
    int sel = i == panelFocus, ink = sel ? (int)(PLR_INK * 255.0f) : 240;
    GfxRect lin = { PNL_X + 14.0f, y, PNL_W - 28.0f, PNL_LINE - 8.0f };
    if (sel) gfx_color(lin, 0.5f * (lin.h / lin.h) * 0.3f, ar, ag, ab, 0.95f * a);
    if (panelSide == PNL_CAST && i == castHeader()) {
      TxtLine h = txt_line(TXT_CAPTION, i18n("Guest stars"), 190, 192, 198, 255);
      txt_draw_alpha(h, lin.x + 12.0f, lin.y + lin.h - h.h - 6.0f, a);
    } else if (panelSide == PNL_CAST && ci) {
      int g = i > ci->nCast ? i - ci->nCast - 1 : -1;
      const char *nameP = g >= 0 ? guests[g].name_str : ci->cast[i].name_str;
      const char *roleP = g >= 0 ? guests[g].role : ci->cast[i].role;
      const char *photo = g >= 0 ? (guests[g].photo[0] ? guests[g].photo : NULL)
                                : ci->cast[i].photo[0] ? ci->cast[i].photo : NULL;
      GfxRect av = { lin.x + 12.0f, lin.y + (lin.h - 52.0f) * 0.5f, 52.0f, 52.0f };
      GLuint t2 = photo ? tex_get_larg(photo, 52.0f) : 0;
      if (t2) {
        gfx_tex_aspect_current = tex_aspect(photo);
        gfx_rect(av, t2, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else {
        gfx_color(av, 0.5f, 0.2f, 0.21f, 0.24f, a);
        gfx_icon((GfxRect){ av.x + 13.0f, av.y + 13.0f, 26.0f, 26.0f }, "plr_users",
                  0.8f, 0.8f, 0.84f, a);
      }
      { TxtLine nm = txt_line_cut(TXT_BODY, nameP, ink, ink, ink, 255,
                                      lin.w - 100.0f);
        TxtLine pp = txt_line_cut(TXT_CAPTION, roleP,
                                      sel ? ink : 190, sel ? ink : 192, sel ? ink : 198, 255,
                                      lin.w - 100.0f);
        float block = nm.h + 4.0f + (roleP[0] ? pp.h : 0.0f);
        float ty = lin.y + (lin.h - block) * 0.5f;
        txt_draw_alpha(nm, av.x + av.w + 20.0f, ty, a);
        if (roleP[0])
          txt_draw_alpha(pp, av.x + av.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
    } else if (panelSide == PNL_QUEUE) {
      int o[QUEUE_MAX], m = queueOthers(o), k = i < m ? cat_index_by_imdb(queue_item(o[i])->imdb) : -1;
      const QueueItem *f = i < m ? queue_item(o[i]) : NULL;
      const CatItem *fc = k >= 0 ? cat_item(k) : NULL;
      const char *art_img = fc ? (fc->poster[0] ? fc->poster : fc->backdrop[0] ? fc->backdrop : NULL) : NULL;
      GfxRect pr = { lin.x + 12.0f, lin.y + 6.0f, 40.0f, lin.h - 12.0f };
      GLuint t2 = art_img ? tex_get_larg(art_img, pr.w) : 0;
      if (!f) continue;
      if (t2) {
        gfx_tex_aspect_current = tex_aspect(art_img);
        gfx_rect(pr, t2, GFX_SNAP, 0, 0, 0, 0.0f, 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else {
        gfx_color(pr, 8.0f / pr.w, 0.2f, 0.21f, 0.24f, a);
        gfx_icon((GfxRect){ pr.x + 14.0f, pr.y + (pr.h - 28.0f) * 0.5f, 28.0f, 28.0f }, "plr_list-video",
                  0.8f, 0.8f, 0.84f, a);
      }
      { TxtLine nm = txt_line_cut(TXT_BODY, f->title_text[0] ? f->title_text : f->imdb, ink, ink, ink, 255,
                                      lin.w - 100.0f);
        TxtLine tp = txt_line(TXT_CAPTION, !strcmp(f->kind, "series") ? i18n("TV Show") : i18n("Filme"),
                                sel ? ink : 190, sel ? ink : 192, sel ? ink : 198, 255);
        float ty = lin.y + (lin.h - nm.h - 4.0f - tp.h) * 0.5f;
        txt_draw_alpha(nm, pr.x + pr.w + 20.0f, ty, a);
        txt_draw_alpha(tp, pr.x + pr.w + 20.0f, ty + nm.h + 4.0f, a * (sel ? 1.0f : 0.85f)); }
    } else if (panelSide == PNL_ASPECT) {
      int o[PLR_ASP_N], m = aspectList(o);
      if (i >= m) continue;
      { TxtLine l = txt_line(TXT_BODY, i18n(player_aspect_label(o[i])), ink, ink, ink, 255);
        txt_draw_alpha(l, lin.x + 24.0f, lin.y + (lin.h - l.h) * 0.5f, a); }
      if (o[i] == aspect) {
        float c = ink / 255.0f;
        gfx_icon((GfxRect){ lin.x + lin.w - 50.0f, lin.y + (lin.h - 26.0f) * 0.5f, 26.0f, 26.0f },
                  "check", c, c, c, a);
      }
    } else if (panelSide == PNL_PLAYBACK) {
      char rot[64];
      int marked;
      if (i < VEL_N) {
        snprintf(rot, sizeof rot, i18n("Speed %.3gx"), VEL_OPTIONS[i]);
        marked = fabs(video_speed_current() - VEL_OPTIONS[i]) < 0.01;
      } else if (i == VEL_N) {
        snprintf(rot, sizeof rot, "%s", sleep_label(SDL_GetTicks()));
        marked = sleep_on();
      } else {
        snprintf(rot, sizeof rot, "%s", i18n("Technical info"));
        marked = statsVisible;
      }
      { TxtLine l = txt_line(TXT_BODY, rot, ink, ink, ink, 255);
        txt_draw_alpha(l, lin.x + 24.0f, lin.y + (lin.h - l.h) * 0.5f, a); }
      if (marked) {
        float c = ink / 255.0f;
        gfx_icon((GfxRect){ lin.x + lin.w - 50.0f, lin.y + (lin.h - 26.0f) * 0.5f, 26.0f, 26.0f },
                  "check", c, c, c, a);
      }
    }
  }
  { TxtLine d = txt_line(TXT_CAPTION2, panelSide == PNL_QUEUE
                             ? i18n("OK   Watch now · Back   Close")
                             : panelSide == PNL_PLAYBACK || panelSide == PNL_ASPECT
                             ? i18n("OK   Choose · Back   Close")
                             : panelSide == PNL_CAST
                             ? i18n("OK   Filmography · Back   Close")
                             : i18n("Back   Close"), 190, 192, 198, 255);
    txt_draw_alpha(d, PNL_X + 28.0f, pY + pH - 40.0f, a); }
}

// Um botao circular do transporte: translucido quando solto, na cor do tema
// quando em foco, e o glifo sempre com o contraste certo contra o fundo dele.
static void buttonCircle(float cx, float cy, float f, float a, int sel) {
  float d = PLR_BTN_D * (1.0f + 0.03f * f);
  GfxRect r = { cx - d * 0.5f, cy - d * 0.5f, d, d };
  if (sel) surfaceFocusPlayer(r, 0.5f, f, 0.96f * a);
}

static float widthPill(const char *label2) {
  TxtLine l = txt_line(TXT_PG_CLOCK, label2, 255, 255, 255, 255);
  return (float)l.w + PLR_BTN_D + 22.0f;
}

static void buttonPill(float x, float cy, float w, float f, float a, int sel) {
  GfxRect r = { x, cy - PLR_BTN_D * 0.5f, w, PLR_BTN_D };
  if (sel) surfaceFocusPlayer(r, 0.5f, f, 0.96f * a);
  else gfx_color(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.17f * a);
}

static void colorSubtitle(int i,int *r,int *g,int *b){
  static const unsigned char c[VIDEO_SUB_NCORES][3]={
    {255,255,255},{255,222,48},{64,224,112},{78,156,255},{255,80,80},{18,18,18}};
  if(i<0||i>=VIDEO_SUB_NCORES)i=0;*r=c[i][0];*g=c[i][1];*b=c[i][2];
}
// DIMMER SUBTITLES ON HDR (1.6.22, setting off by default). On an OLED in HDR
// the graphics plane's full white sits far above the picture's own white and
// glares; 72 % brings it close to the picture. Text subtitles only: picture
// (PGS) subtitles keep the disc's own levels.
static int subtitleHdrSmooth(void){
  const char *h;
  if(!settings_subtitle_hdr_smooth()) return 0;
  if(video_has_dolby_vision()) return 1;
  h=video_hdr();
  return h && h[0] && strcasecmp(h,"none") && strcasecmp(h,"SDR");
}
// DIMMER CONTROLS ON HDR (1.6.24, NuvioTV 1.1.0, on by default): the same
// glare as the subtitles, but for the whole control layer. 0.75 keeps the
// white focus pill readable while taking the edge off on an OLED in HDR.
#define PLR_HDR_UI 0.75f
static int controlsHdr(void){
  const char *h;
  if(!settings_controls_hdr()) return 0;
  if(video_has_dolby_vision()) return 1;
  h=video_hdr();
  return h && h[0] && strcasecmp(h,"none") && strcasecmp(h,"SDR");
}
static void smoothHdr(int *r,int *g,int *b){
  if(!subtitleHdrSmooth()) return;
  *r=*r*72/100; *g=*g*72/100; *b=*b*72/100;
}

// Um bloco ASS na tela: quem manda em cada coisa.
//   tamanho, peso, sombra, opacidade, fundo -> SEMPRE a pessoa (acessibilidade)
//   cor  -> o arquivo, a nao ser que a pessoa tenha mexido na cor (PLR_SUB_COLOR)
//   lugar -> \pos / \an do arquivo; sem eles, a posicao da folha
// O \pos vem em PlayResX/PlayResY do cabecalho e vira pixel de tela por regra
// de tres. A ancora ASS e a do libass: 1-3 base, 4-6 meio, 7-9 topo; 1/4/7
// esquerda, 2/5/8 centro, 3/6/9 direita.
#define SUB_LINES_MAX 6
#define SUB_WIDTH_MAX 1492.f
typedef struct { TxtLine color[SUB_LINES_MAX], border[SUB_LINES_MAX]; int n; float w, h, lineH; } SubBlock;

static void addLineSubtitle(SubBlock *bl, TxtStyle est, const char *line,
                                  int r, int g, int b, TxtFamily fam, int enf) {
  if (!*line || bl->n >= SUB_LINES_MAX) return;
  bl->color[bl->n] = txt_line_cut_emphasis(est, line, r, g, b, 255,
                                         SUB_WIDTH_MAX, fam, enf);
  bl->border[bl->n] = subStyle.border
    ? txt_line_shadow_emphasis(est, line, SUB_WIDTH_MAX, fam, enf)
    : (TxtLine){0};
  if (bl->color[bl->n].w > bl->w) bl->w = bl->color[bl->n].w;
  if (bl->color[bl->n].h > bl->lineH * 1.15f) bl->lineH = bl->color[bl->n].h;
  bl->n++;
}

// SRT e o texto entregue pelo player nativo frequentemente trazem quebras
// fixas para outra largura de tela. Juntar a mesma fala deixa a largura real
// deste overlay decidir onde quebrar; uma nova fala marcada por travessao
// continua em linha propria. ASS posicionado preserva a diagramacao do autor.
static int newSpeechSubtitle(const char *s) {
  return (s[0] == '-' && s[1] == ' ') ||
         (!strncmp(s, "\xe2\x80\x93", 3) && s[3] == ' ') ||
         (!strncmp(s, "\xe2\x80\x94", 3) && s[3] == ' ');
}

static void joinLinesSubtitle(const char *src, char *dst, size_t capacity) {
  size_t n = 0;
  while (*src && n + 1 < capacity) {
    if (*src == '\n' || *src == '\r') {
      while (*src == '\n' || *src == '\r' || *src == ' ' || *src == '\t') src++;
      if (n && *src) dst[n++] = newSpeechSubtitle(src) ? '\n' : ' ';
    } else if (*src == ' ' || *src == '\t') {
      if (n && dst[n-1] != ' ' && dst[n-1] != '\n') dst[n++] = ' ';
      src++;
    } else dst[n++] = *src++;
  }
  while (n && (dst[n-1] == ' ' || dst[n-1] == '\n')) n--;
  dst[n] = 0;
}

// Se uma fala nao couber em uma linha, divide perto do meio. O corte guloso
// anterior podia deixar uma segunda linha com so uma ou duas palavras.
static void balanceSubtitle(char *text, TxtStyle est, TxtFamily fam, int enf,
                              int hadBreaks) {
  char *best = NULL;
  float diff = SUB_WIDTH_MAX;
  // Quem ja tinha quebras conserva duas linhas quando a fala e comprida;
  // para uma fala escrita em uma linha, so quebra se passar da area segura.
  float limitOne = hadBreaks ? 1050.f : SUB_WIDTH_MAX;
  if (strchr(text, '\n') || txt_measure_emphasis(est, text, fam, enf) <= limitOne)
    return;
  for (char *p = strchr(text, ' '); p; p = strchr(p + 1, ' ')) {
    float left, right, d;
    *p = 0;
    left = txt_measure_emphasis(est, text, fam, enf);
    right = txt_measure_emphasis(est, p + 1, fam, enf);
    *p = ' ';
    if (left > SUB_WIDTH_MAX || right > SUB_WIDTH_MAX) continue;
    d = left > right ? left - right : right - left;
    if (d < diff) { diff = d; best = p; }
  }
  if (best) *best = '\n';
}

static void buildBlock(const SubtitleCue *c, TxtStyle est, int r, int g, int b, SubBlock *bl) {
  char text[768], *line, *saves;
  TxtFamily fam = subStyle.source2 >= 0 && subStyle.source2 < TXT_FAMILY_N
                 ? (TxtFamily)subStyle.source2 : TXT_FAMILY_NETFLIX;
  int enf = ((subStyle.bold_on || c->bold_on) ? TXT_ENF_BOLD : 0) |
            (c->italic_on ? TXT_ENF_ITALIC : 0);
  bl->n = 0; bl->w = 0; bl->h = 0;
  // No Enhanced webOS a folha usa 4,4vh a 100% e line-height 1.2, sem gap.
  bl->lineH = 48.f * (50 + (est - TXT_SUB_50) * 10) / 100.f * 1.2f;
  if (c->an == 0 && c->resX == 0.f && c->resY == 0.f) {
    joinLinesSubtitle(c->text, text, sizeof text);
    balanceSubtitle(text, est, fam, enf, strchr(c->text, '\n') != NULL);
  } else snprintf(text, sizeof text, "%s", c->text);
  line = strtok_r(text, "\n", &saves);
  while (line && bl->n < SUB_LINES_MAX) {
    char current[768] = "", candidate[768];
    char *word, *savesWord;
    word = strtok_r(line, " \t", &savesWord);
    while (word && bl->n < SUB_LINES_MAX) {
      snprintf(candidate, sizeof candidate, "%s%s%s", current,
               *current ? " " : "", word);
      if (*current && txt_measure_emphasis(est, candidate, fam, enf) > SUB_WIDTH_MAX) {
        addLineSubtitle(bl, est, current, r, g, b, fam, enf);
        snprintf(current, sizeof current, "%s", word);
      } else snprintf(current, sizeof current, "%s", candidate);
      word = strtok_r(NULL, " \t", &savesWord);
    }
    addLineSubtitle(bl, est, current, r, g, b, fam, enf);
    line = strtok_r(NULL, "\n", &saves);
  }
  bl->h = bl->n * bl->lineH;
}

static void drawBlock(const SubBlock *bl, float x0, float y,
                          float alphaText, float alphaShadow, int aligns) {
  int i;
  for (i = 0; i < bl->n; i++) {
    TxtLine l = bl->color[i];
    // alinha: 0 esquerda (x0 e a borda esquerda), 1 centro (x0 e o centro),
    // 2 direita (x0 e a borda direita).
    float x = aligns == 0 ? x0 : aligns == 1 ? x0 - l.w * .5f : x0 - l.w;
    float yy = y + (bl->lineH - l.h) * .5f;
    if (subStyle.bg) { float fa = subStyle.bg * .25f * alphaShadow; gfx_color((GfxRect){x-4,y,l.w+8,bl->lineH},0,0,0,0,fa); }
    if (bl->border[i].tex) {
      // A sombra tem alpha proprio no web; a opacidade da pessoa afeta so o
      // glifo claro. A textura ja contem as tres camadas desfocadas.
      txt_draw_alpha(bl->border[i], x-20, yy-20, alphaShadow);
    }
    txt_draw_alpha(l, x, yy, alphaText); y += bl->lineH;
  }
}

// LIMPA o texto que o AVPlay entrega no onsubtitlechange (#122): SRT vem com
// <i>, <b>, <font ...> e <br>; ASS com {\\tags} e \\N. O overlay desenha texto
// puro, linha por linha. Exposto para a regressao.
void player_clear_subtitle_native(char *s) {
  char *r = s, *w = s;
  while (*r) {
    if (*r == '<') {
      if (!strncasecmp(r, "<br", 3)) *w++ = '\n';
      while (*r && *r != '>') r++;
      if (*r) r++;
    } else if (*r == '{' && r[1] == '\\') {
      while (*r && *r != '}') r++;
      if (*r) r++;
    } else if (*r == '\\' && (r[1] == 'N' || r[1] == 'n')) { *w++ = '\n'; r += 2; }
    else if (*r == '\\' && r[1] == 'h') { *w++ = ' '; r += 2; }
    else if (*r == '\r') r++;
    else if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; }
    else if (!strncmp(r, "&lt;", 4))  { *w++ = '<'; r += 4; }
    else if (!strncmp(r, "&gt;", 4))  { *w++ = '>'; r += 4; }
    else if (!strncmp(r, "&quot;", 6)) { *w++ = '"'; r += 6; }
    else *w++ = *r++;
  }
  *w = 0;
  // Sem linhas vazias nas pontas: um "\n" final viraria um bloco mais alto.
  while (w > s && (w[-1] == '\n' || w[-1] == ' ')) *--w = 0;
  r = s; while (*r == '\n' || *r == ' ') r++;
  if (r != s) memmove(s, r, strlen(r) + 1);
}

int player_text_subtitle_native(char *dst, int size) {
  if (!video_subtitle_native(dst, size)) return 0;
  player_clear_subtitle_native(dst);
  return dst[0] != 0;
}

/* O uMS da C9 limita fonte e escala. OpenSubtitles passa por este overlay
 * SDL/GLES, exatamente como o overlay HTML do app web. Desde o #92 tambem
 * desenha ASS: varios blocos ao mesmo tempo, cada um no seu lugar. */
/* Onde o video esta NESTE quadro — e ali que o ASS e composto: as placas do
 * arquivo sao posicionadas em cima da imagem, nao da tela. Segue o mesmo
 * caminho do plano de hardware: miniatura, animacao da janela, modo de
 * proporcao (inclusive o retangulo virtual que passa da tela no zoom) e o
 * recuo do painel de creditos. Sem as dimensoes do quadro, a tela inteira. */
static PlrRect areaVideoSubtitle(void) {
  PlrRect r = { 0.0f, 0.0f, NV_SCREEN_W, NV_SCREEN_H }, d, o;
  if (video_width() < 2 || video_height() < 2) return r;
  if (mini) return miniDest();
  if (janActive) return janNow;
  r = aspectRect(aspect);
  if (shrinks > 0.999f) return r;
  d = aspectVisible(aspect);
  o = destWithIndent(d);
  r.x = o.x + (r.x - d.x) * shrinks;
  r.y = o.y + (r.y - d.y) * shrinks;
  r.w *= shrinks; r.h *= shrinks;
  return r;
}

/* Tamanho da folha aplicado ao ASS: 100 % usa a base do app nas falas; o
 * resto escala junto com os eventos especiais que mantem o estilo do arquivo. */
static double scaleSourceAss(void) {
  int pct = subStyle.size2;
  if (pct < 50) pct = 50;
  if (pct > 200) pct = 200;
  return pct / 100.0;
}

static void drawSubtitleExternal(void){
  // A faixa embutida so aparece pelo overlay quando a janela extraida cobre
  // a cena. Durante leitura/seek a TV ainda a desenha, sem duplicar linhas.
  subtitle_pump();
  // PGS (Blu-ray image subtitles): the TV does not list them, the app decodes
  // them (subtitle_engine.c -> imgsub) and draws the bitmaps over the picture.
  // The size setting does not apply (it is a picture); opacity and delay do.
  if (subtitle_engine_image()) {
    PlrRect area = areaVideoSubtitle();
    area.y -= subUpA;   // picture subtitles rise with the text ones
    float alpha = (subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:
                   subStyle.opacity==1?.75f:1.f) * entry;
    imgsub_draw(subtitle_engine_image_owner(), player_sub_time_file(posSubtitle()),
                    area.x, area.y, area.w, area.h, alpha);
    return;
  }
  imgsub_gl_clear();
  if (tracks_subtitle_embedded_in_tv()) return;
  /* ASS completo: libass preserva a composicao de placas e efeitos, mas as
   * falas recebem o mesmo estilo do overlay SRT. */
  int r, g, b;
  ass_render_apply_invalidation();
  colorSubtitle(subStyle.color, &r, &g, &b);
  smoothHdr(&r, &g, &b);
  ass_render_set_style(subStyle.bold_on, subStyle.border != 0,
                           (r << 16) | (g << 8) | b,
                           subStyle.bg, subStyle.pos2);
  ass_render_set_color(0, 0, 0, 0);
  if (ass_render_active()) {
    PlrRect area = areaVideoSubtitle();
    float alpha = (subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:
                   subStyle.opacity==1?.75f:1.f) * entry;
    ass_render_set_layout(area.x, area.y, area.w, area.h,
                             video_width(), video_height(), scaleSourceAss());
    ass_render_draw(player_sub_time_file(posSubtitle()), 0, alpha,
                        0, 0, NV_SCREEN_W, NV_SCREEN_H);
    return;
  }
  SubtitleCue cues[SUBTITLE_SIMULTANEOUS];
  int n = subtitle_cues(player_sub_time_file(posSubtitle()), 0, cues, SUBTITLE_SIMULTANEOUS), i;
  // Sem legenda externa, a EMBUTIDA que o player nativo nao desenha (#122):
  // o mesmo overlay, com a mesma folha de estilo da pessoa.
  if (n <= 0 && subtitle_state() == SUB_OFF && withVideo && player_text_subtitle_native(cues[0].text, sizeof cues[0].text)) {
    cues[0].start = cues[0].end_pos = 0; cues[0].an = 0; cues[0].bold_on = cues[0].italic_on = 0;
    cues[0].color = -1; cues[0].posX = cues[0].posY = -1.f; cues[0].resX = cues[0].resY = 0.f;
    cues[0].order = 0;
    n = 1;
  }
  if (n <= 0) return;
  int pct=subStyle.size2;if(pct<50)pct=50;if(pct>200)pct=200;pct=(pct/10)*10;
  TxtStyle est=(TxtStyle)(TXT_SUB_50+(pct-50)/10);colorSubtitle(subStyle.color,&r,&g,&b);
  float alpha=(subStyle.opacity==3?.25f:subStyle.opacity==2?.5f:subStyle.opacity==1?.75f:1.f)*entry;
  // A pilha "normal" (sem \pos e sem \an, ou \an 2): empilha de baixo para
  // cima a partir da base da folha, como o SRT sempre fez.
  float base=NV_SCREEN_H * .92f; // bottom: 8vh, inclusive com controles abertos
  // Mesmo deslocamento do Enhanced: cada 5 pontos sobe 2vh (21,6 px em 1080).
  base-=(subStyle.pos2-5)*4.32f;
  base-=subUpA;                    // clear of the controls while they show
  float baseTop = 80.f;             // pilha do \an8 (letreiros), de cima para baixo
  float baseMiddle = NV_SCREEN_H * .5f;
  for (i = 0; i < n; i++) {
    const SubtitleCue *c = &cues[i];
    SubBlock bl;
    int cr = r, cg = g, cb = b;
    int an = c->an > 0 && c->an <= 9 ? c->an : 2;
    int aligns = (an - 1) % 3;        // 0 esq, 1 centro, 2 dir
    int queue   = (an - 1) / 3;        // 0 base, 1 meio, 2 topo
    if (c->color >= 0 && !player_sub_style_played(PLR_SUB_COLOR)) { cr = (c->color >> 16) & 255; cg = (c->color >> 8) & 255; cb = c->color & 255; }
    smoothHdr(&cr, &cg, &cb);
    buildBlock(c, est, cr, cg, cb, &bl);
    if (!bl.n) continue;
    if (c->posX >= 0.f && c->posY >= 0.f && c->resX > 0.f && c->resY > 0.f) {
      // \pos: o ponto e a ANCORA do bloco (libass): x conforme alinha, y a
      // base/meio/topo do bloco conforme a fila.
      float x = c->posX * NV_SCREEN_W / c->resX, y = c->posY * NV_SCREEN_H / c->resY;
      float yTop = queue == 0 ? y - bl.h : queue == 1 ? y - bl.h * .5f : y;
      if (yTop < 0) yTop = 0; if (yTop + bl.h > NV_SCREEN_H) yTop = NV_SCREEN_H - bl.h;
      drawBlock(&bl, x, yTop, alpha, entry, aligns);
      continue;
    }
    { float margin = 60.f;
      float x = aligns == 0 ? margin : aligns == 1 ? NV_SCREEN_W * .5f : NV_SCREEN_W - margin;
      if (queue == 2)      { drawBlock(&bl, x, baseTop, alpha, entry, aligns); baseTop += bl.h; }
      else if (queue == 1) { drawBlock(&bl, x, baseMiddle - bl.h * .5f, alpha, entry, aligns); baseMiddle += bl.h; }
      else                { base -= bl.h; drawBlock(&bl, x, base, alpha, entry, aligns); } }
  }
}

// PONTEIRO (#99). Os alvos mexem nas MESMAS variaveis das setas (botao,
// barFocus, skipFocus) e todos acordam os controles: mexer a mao sobre o
// video e o "toque" que faz a barra subir. Clicar no video (fora dos
// controles) e o OK dos controles escondidos: Play/Pause.
static float barPtrX, barPtrW = NV_SCREEN_W;
static int pointerNoPlayer(void) {
  return pointer_active() && is_open && !leaving &&
         !posplay_visible() && !pause_screen_visible();
}
static void pointerWake(int a, int b) { (void)a; (void)b; soBar = 0; wake(); }
static void pointerPlayPause(int a, int b) {
  (void)a; (void)b;
  button = buttonTransport = PLR_PLAY; barFocus = 0; skipFocus = 0;
  togglePlaying(); wake();
}
static void pointerButton(int i, int b) {
  (void)b;
  previewUntil=0;
  if (i < 0 || i >= PLR_NBTNS) return;
  button = i; buttonTransport = i;
  barFocus = 0; skipFocus = 0; wake();
}
static void pointerClickButton(int i, int b) {
  (void)b;
  if (i < 0 || i >= PLR_NBTNS) return;
  button = i; buttonTransport = i;
  barFocus = 0; skipFocus = 0;
  enableButton(i);
}
static void pointerBar(int a, int b) { (void)a; (void)b; barFocus = 1; skipFocus = 0; wake(); }
// Clique na barra PROCURA ali — o que o mouse faz em qualquer player. Canal ao
// vivo nao tem para onde ir.
static void pointerFetch(int a, int b) {
  float f;
  (void)a; (void)b;
  wake();
  if (ehChannel() || durationSec <= 0.0f || barPtrW <= 0.0f) return;
  f = anim_clamp((pointer_x() - barPtrX) / barPtrW, 0.0f, 1.0f);
  posSec = f * durationSec;
  if (withVideo) playerSeek(posSec);
}
static void pointerSkip(int a, int b) { (void)a; (void)b; skipFocus = 1; barFocus = 1; wake(); }

static void drawActionsEpisode(void){
  const CatEp *next=player_next_episode();double end_pos;int kind=0;
  int span=intro_active(posSec,&end_pos,&kind);
  // A CAIXA DE "Próximo episódio" QUE FICAVA AQUI FOI APAGADA. Era um retangulo
  // de posicao fixa em {420,720} que caia por cima da barra de tempo, sem foco
  // e sem parecer clicavel — o dono fotografou. O proximo episodio agora e um
  // cartao no molde do de episodes.c, desenhado por posplay.c, ancorado acima
  // dos controles e com a mesma janela de aparicao que esta caixa usava
  // (offerNext). Duas interfaces para a mesma coisa na mesma tela era o
  // defeito de fundo; sobrou uma.
  (void)next;
  if (posplay_visible()) { skipFocus = 0; return; }
  if (pillNext()) { span = 1; kind = -1; }
  if(!span){skipFocus=0;return;}
  {
    // .player-skip-intro: left 64, bottom 60; com controles em pe sobe para
    // cima deles (.is-raised). O deslize acompanha `anim`, a mesma mola dos
    // controles, para o botao nao pular de lugar.
    const char *rot=kind==-1?i18n("Next episode"):
                    kind==INTRO_SUMMARY?i18n("Skip recap"):
                    kind==INTRO_CREDITS?i18n("Skip credits"):
                    i18n("Skip intro");
    int sel=skipFocus&&visible;
    int ink = PLR_INK_I;
    TxtLine t=sel?txt_line(TXT_BODY,rot,ink,ink,ink,255):txt_line(TXT_BODY,rot,250,250,252,255);
    // Com controles visiveis, ancora em 664: deixa 72 px de ar ate o titulo
    // (que comeca em ~808) e o botao compacto de 72 px nao invade essa area.
    const float h=72.0f, side=28.0f, sideIcon=36.0f, interval=16.0f;
    float w=t.w+side*2.0f+sideIcon+interval;
    float y=(NV_SCREEN_H-60.0f-h)-anim*(NV_SCREEN_H-60.0f-h-664.0f);
    // "Next episode" sits bottom-RIGHT, where the Up Next card was, so the
    // way back is found where the offer had been. Intro/recap/credits skips
    // stay at the left, as on the web.
    float px0 = kind==-1 ? NV_SCREEN_W-96.0f-w : 64.0f;
    const char *ico = kind==-1 ? "play" : "avancar";
    GfxRect p={px0,y,w,h};
    if (pointerNoPlayer()) pointer_target(p.x, p.y, p.w, p.h, pointerSkip, NULL, 0, 0);
    if(sel) surfaceFocusPlayer(p,.27f,1.0f,.96f*entry);
    else gfx_color(p,.27f,.118f,.118f,.118f,.85f*entry);
    { float inkIcon = sel ? PLR_INK : 1.0f;
      gfx_icon((GfxRect){px0+side,y+(h-sideIcon)*0.5f,sideIcon,sideIcon},
                ico,inkIcon,inkIcon,inkIcon,entry); }
    // O icone e o texto formam um unico grupo: padding simetrico e cada um
    // centralizado pela propria caixa evitam o aspecto de icone solto na pilula.
    txt_draw_alpha(t,px0+side+sideIcon+interval,
                       y+(h-t.h)*0.5f,entry);
  }
}

static void drawStatsPlayer(void) {
  if (!statsVisible) return;
  GfxRect panel = { NV_SCREEN_W - 478.0f, 42.0f, 430.0f, 236.0f };
  float x = panel.x + 26.0f, y = panel.y + 22.0f;
  char value[64];
  const VideoTrack *audio = video_audio(video_audio_current());
  gfx_color(panel, 0.10f, 0.04f, 0.045f, 0.06f, 0.90f * entry);
  TxtLine title_text = txt_line(TXT_PG_CLOCK, i18n("Playback statistics"),
                              255, 255, 255, 255);
  txt_draw_alpha(title_text, x, y, entry);
  y += title_text.h + 14.0f;
  const char *labels[4] = { i18n("Player"), i18n("Resolution"),
                             i18n("Buffer ahead"), i18n("Selected audio") };
  const char *values[4] = { i18n("Native webOS"), value, NULL,
                             audio ? audio->label2 : "" };
  snprintf(value, sizeof value, "%d × %d", video_width(), video_height());
  char buffer[40];
  snprintf(buffer, sizeof buffer, "%.1f s",
           fmax(0.0, video_buffer_end() - posSec));
  values[2] = buffer;
  for (int i = 0; i < 4; i++) {
    TxtLine l = txt_line_cut(TXT_PG_END, labels[i], 175, 178, 184, 255, 170);
    TxtLine v = txt_line_cut(TXT_PG_END, values[i], 245, 246, 250, 255, 204);
    txt_draw_alpha(l, x, y, entry);
    txt_draw_alpha(v, panel.x + panel.w - 26.0f - v.w, y, entry);
    y += 33.0f;
  }
}

// The "+0:50" / "-1:40" pill above the bar's marker while seeking (and for
// 2.8 s after). Accent-filled so it reads at three metres; it slides with the
// marker and stays inside [xMin, xMax].
static void drawDelta(float mx, float yBase, float xMin, float xMax,
                          float a, float fr, float fg, float fb, Uint32 now) {
  float left2, al, d, w, h, x, y;
  char txt[32], t[24];
  if (!deltaUntil || (Sint32)(deltaUntil - now) <= 0) return;
  d = deltaTarget;
  if (fabsf(d) < 0.5f) return;
  left2 = (float)(Sint32)(deltaUntil - now);
  al = a * anim_clamp(left2 / 300.0f, 0.0f, 1.0f);
  fmtTime(t, sizeof t, fabsf(d), 0);
  snprintf(txt, sizeof txt, "%s%s", d > 0 ? "+" : "-", t);
  { TxtLine l = txt_line(TXT_TITLE3, txt, 255, 255, 255, 255);
    float lum = 0.2126f * fr + 0.7152f * fg + 0.0722f * fb;
    w = (float)l.w + 40.0f; h = (float)l.h + 16.0f;
    x = anim_clamp(mx - w * 0.5f, xMin, xMax - w);
    y = yBase - h;
    gfx_color((GfxRect){ x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f }, 0.5f, 0, 0, 0, 0.35f * al);
    gfx_color((GfxRect){ x, y, w, h }, 0.5f, fr, fg, fb, 0.96f * al);
    if (lum > 0.6f) l = txt_line(TXT_TITLE3, txt, 20, 20, 24, 255);
    txt_draw_alpha(l, x + 20.0f, y + 8.0f, al); }
}

void player_draw(Uint32 now) {
  (void)now;
  if (!is_open) return;
  seekr_pump();
  const CatItem *c = item();
  // COR VIVA: o titulo que TOCA manda na cor (abrindo, OSD, pausa, pos-play),
  // acima de tudo. A chave e a arte da tela de abertura logo abaixo; se ela
  // ainda nao tem paleta, fica a do detalhe, que e o mesmo titulo. Canal ao
  // vivo nao pede: o logo do canal nao e cor de titulo, e o zap trocaria a
  // cor da tela a cada canal.
  if (c && c->backdrop[0] && !player_id_channel()[0]) {
    live_color_set(hero_art_url(c), LIVE_COLOR_PLAYER);
    if (c->logo[0]) live_color_set_logo(hero_art_logo_session(c), LIVE_COLOR_PLAYER);
  }

  // --- o quadro de video ---
  // Com pipeline nao ha o que desenhar: o video esta num plano de hardware ATRAS
  // desta superficie, e o que se faz aqui e abrir o buraco por onde ele aparece.
  // O furo tem de sair DAQUI e nao no fim do quadro: feito por ultimo ele
  // apagaria os proprios controles. Tudo o que vem depois (veu, barra, textos)
  // desenha por cima do buraco e continua visivel, porque o alpha do blend e
  // somado — um veu a 60% sobre o furo devolve 0.6 de opacidade, que e
  // exatamente o escurecimento que se quer sobre o video.
  //
  // Sem pipeline, o lugar do quadro fica com a arte-chave parada. GFX_CARD com
  // raio 0 e o quad de tela inteira: o recorte (cover) do shader e o que impede
  // a arte 16:9 de esticar quando a tela nao for exatamente 16:9.
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  if (player_with_video() && !player_loading()) {
#if defined(NV_MAC_VIDEO)
    gfx_color(screen, 0, 0, 0, 0, 1);
    mac_video_draw();
#else
    // O furo acompanha o MESMO retangulo que foi ao plano de hardware, cortado
    // na tela. Furar sempre a tela inteira, como antes, deixava faixa preta nos
    // modos que nao ocupam tudo ("Original" num 2.39:1 entregue como 2.39:1):
    // o furo mostrava o nada atras do plano em vez de mostrar o plano.
    PlrRect r = destWithIndent(aspectVisible(aspect));
    GfxRect hole;
    hole.x = r.x; hole.y = r.y; hole.w = r.w; hole.h = r.h;
    // Fora do furo fica PRETO, e nao a arte-chave: e o que a TV mostra ao lado
    // do plano de video, e pintar outra coisa ali criaria uma borda que nao
    // existe no aparelho.
    // CRESCENDO DO PREVIEW DO GUIA: o furo segue o retangulo do degrau, com
    // canto arredondado, e fora dele NAO ha preto — o guia continua a vista
    // em volta ate o video tomar a tela.
    if (janActive) {
      GfxRect fa = { janNow.x, janNow.y, janNow.w, janNow.h };
      gfx_hole_radius(fa, (16.0f * (1.0f - janT)) / (fa.h > 1.0f ? fa.h : 1.0f));
    } else {
      if (hole.w < NV_SCREEN_W - 0.5f || hole.h < NV_SCREEN_H - 0.5f)
        gfx_color(screen, 0.0f, 0, 0, 0, 1.0f);
      if (hole.w > 0.0f && hole.h > 0.0f) gfx_hole(hole);
    }
#endif
  } else {
    // CANAL NAO TEM BACKDROP, TEM LOGO. O addon de canais manda a MESMA imagem
    // em poster/background, e ela e a marca do canal — um PNG pequeno, com
    // fundo proprio. Esticada para 1920x1080 ela vira um borrao gigante atras da
    // interface, que foi o que o dono viu e pediu para tirar: "deixe o fundo
    // preto ao inves do logo no background". A marca passa a ser desenhada no
    // tamanho dela, no centro, onde antes ficava o nome em texto.
    // A MESMA POLITICA DE TELA CHEIA do destaque e do detalhe: o fundo guardado
    // no catalogo e o do card, e aqui ele ocupa 1920.
    const char *art_img = (c && c->backdrop[0] && !player_id_channel()[0])
                     ? hero_art_url(c) : NULL;
    GLuint tex = art_img ? tex_get_hero(art_img) : 0;   // ocupa a tela inteira
    if (tex) {
      gfx_tex_aspect_current = tex_aspect(art_img);
      gfx_rect(screen, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, entry);
      gfx_tex_aspect_current = 0.0f;
    } else if (player_id_channel()[0]) {
      // PRETO de verdade no canal, e nao o quase-preto da interface: com o
      // video entrando por tras da pagina, qualquer tinta aqui e uma camada a
      // mais sobre o plano de hardware.
      gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, entry);
    } else {
      gfx_color(screen, 0.0f, 0.04f, 0.04f, 0.05f, entry);
    }
  }

  // Indicador de abertura: pontos pulsando no centro, sobre a arte escurecida.
  // Um giro exigiria rotacao no shader; tres pontos em contrafase dizem a mesma
  // coisa com o que ja existe, e leem bem de longe.
  if (player_loading()) {
    GfxRect dark = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    int k;
    gfx_color(dark, 0.0f, 0, 0, 0, 0.55f * entry);
    // A MARCA DO CANAL VEM DO BACKDROP QUANDO NAO HA `logo`. O FrostView (e os
    // addons de canal em geral) nao preenche `logo`: manda a marca em poster e
    // background. Sem esta linha caia-se no nome em texto — que e justamente o
    // texto que o dono pediu para trocar pela marca.
    const char *brand = c ? hero_art_logo_session(c) : NULL;
    if (!brand && c && player_id_channel()[0] && c->backdrop[0]) brand = c->backdrop;
    // Home/detalhe já normalizam logos TMDB; o player era o único consumidor
    // que usava c->logo cru e criava uma segunda chave para a mesma arte.
    GLuint logo = brand ? tex_get_larg_any(brand, 520) : 0;
    if (logo) {
      float ar = tex_aspect(brand), w = 520, h = ar > 0 ? w / ar : 120;
      if (h > 160) { h = 160; w = h * ar; }
      gfx_rect((GfxRect){(NV_SCREEN_W-w)*.5f,NV_SCREEN_H*.5f-h-60,w,h},logo,
               tex_brand_dark(brand)?GFX_BRAND:GFX_TEXT,0,0,0,0,.95f,.95f,.97f,entry);
    } else {
      TxtLine t = txt_line_cut(TXT_COND_TITLE2,c?c->title_text:"Playing",240,241,244,255,680);
      txt_draw_alpha(t,(NV_SCREEN_W-t.w)*.5f,NV_SCREEN_H*.5f-150,entry);
    }
    // Anel com cauda luminosa, animado sem novas texturas por quadro.
    { float fr, fg, fb;
      colorFocusPlayer(&fr, &fg, &fb);
      for (k = 0; k < 12; k++) {
      float ang = k * 6.2831853f / 12.0f + now * .006f;
      float br = .18f + .82f * k / 11.0f;
      GfxRect pt = {NV_SCREEN_W*.5f + cosf(ang)*24 - 4,
                    NV_SCREEN_H*.5f + sinf(ang)*24 - 4,8,8};
      gfx_color(pt,.5f,fr,fg,fb,br*entry);
      }
    }
    { TxtLine lc = txt_line(TXT_COND_CALLOUT, "Opening source", 236, 237, 242, 255);
      txt_draw_alpha(lc, NV_SCREEN_W * 0.5f - lc.w * 0.5f,
                         NV_SCREEN_H * 0.5f + 50, 0.85f * entry); }
    if (lineEp[0]) {
      TxtLine le = txt_line_cut(TXT_COND_PG_END,lineEp,196,198,204,255,680);
      txt_draw_alpha(le,(NV_SCREEN_W-le.w)*.5f,NV_SCREEN_H*.5f+94,entry);
    }
  }
  if (errorSource) {
    gfx_color(screen,0,.02f,.02f,.025f,.65f);
    // Cortadas na largura: o motivo leva o nome do addon, que e da pessoa.
#if defined(__APPLE__) && !defined(NV_MAC_VIDEO)
    // O Mac e um ambiente de teste da interface: nao possui AVPlay da TV.
    // O erro de fonte generico era enganoso ao testar a miniatura Seekr aqui.
    const char *titleError="Video playback available on the TV";
    const char *hintError="To test the preview on Mac, point at the progress bar.";
#else
    const char *titleError=errorTitle, *hintError=errorHint;
    if(!errorTitle[0]) explainError(&titleError,&hintError);
    else if(!errorHint[0]) hintError="";
#endif
    TxtLine er=txt_line_cut(TXT_CALLOUT,titleError,240,241,243,255,NV_SCREEN_W-240);
    txt_draw_alpha(er,(NV_SCREEN_W-er.w)*.5f,400,entry);
    TxtLine aj=txt_line_cut(TXT_PG_END,hintError,192,194,200,255,NV_SCREEN_W-240);
    txt_draw_alpha(aj,(NV_SCREEN_W-aj.w)*.5f,448,entry);
    // The one-press fix, as a pill: what OK does here.
    if(!ehChannel()) {
      const char *action = stream_n() > 1 ? "OK  Try the next source   ·   ↑  All sources"
                                        : "OK  Open Sources";
      float ar,ag,ab; settings_accent(&ar,&ag,&ab);
      TxtLine la=txt_line(TXT_PG_END,action,settings_ink_focus(),settings_ink_focus(),settings_ink_focus(),255);
      GfxRect pil={(NV_SCREEN_W-la.w-56.0f)*.5f,512,(float)la.w+56.0f,(float)la.h+24.0f};
      gfx_color(pil,.5f,ar,ag,ab,entry);
      txt_draw_alpha(la,pil.x+28.0f,pil.y+12.0f,entry);
    }
  }
  // Enquanto a fonte abre, so a arte e o estado de carregamento ficam visiveis.
  // O OSD abaixo ainda pode estar aberto pela fonte anterior e mostraria uma
  // barra em 0:00 e controles que nao fazem sentido antes do video ficar pronto.
  if (player_loading()) return;

  // --- aviso de troca de modo de proporcao ---------------------------------
  // Ele e desenhado ANTES do corte por `a`: a tecla de proporcao funciona com
  // os controles escondidos, e um aviso que so aparecesse com a barra em pe
  // deixaria a troca sem nenhuma confirmacao no caso mais comum.
  if (toastUntil > now) {
    // Some com fade nos ultimos 200ms, que e a `transition: opacity 200ms` do
    // bloco de TV. Aparecer e sumir de estalo le como falha de desenho.
    float left2 = (float)(toastUntil - now);
    float at = (left2 < 200.0f ? left2 / 200.0f : 1.0f) * entry;
    // ONE COMPACT DARK PILL near the top for every notice. Since 2026-12-06
    // (Roro: "the toasts are too big") the aspect-mode toast uses it too: it
    // was a 128 px accent pill with 56 px bold text, the web's TV CSS, which
    // shouted from across the room. The picker list is now the main way to
    // change the mode; this toast only confirms the 0-key shortcut.
    const char *text = toastText[0] ? toastText : player_aspect_label(aspect);
    TxtLine l = txt_line_cut(TXT_BODY, text, 238, 238, 240, 242,
                                 NV_SCREEN_W - 400.0f);
    float pw = (float)l.w + 56.0f, ph = 56.0f;
    // Raio e FRACAO do menor lado (ver gfx.h): 0.5 e a pilula completa.
    GfxRect pil = { (NV_SCREEN_W - pw) * 0.5f, 56.0f, pw, ph };
    gfx_color(pil, 0.5f, .07f, .075f, .085f, 0.90f * at);
    gfx_ring(pil, 0.5f, 1, 1, 1, 1, .12f * at);
    txt_draw_alpha(l, pil.x + (pw - l.w) * 0.5f,
                       pil.y + (ph - (float)l.h) * 0.5f, at);
  }

  // ANTES do corte por `a`: desenha-lo depois do `return` de "tocando limpo"
  // faria dele um painel que so aparece quando ja ha barra na tela.
  //
  // O overlay de pausa usa a tela inteira, como no Enhanced. O argumento de
  // base permanece apenas para manter a interface do modulo.
  pause_screen_draw(now, NV_SCREEN_H - PLR_PAD_Y);

  // O PAINEL DE POS-REPRODUCAO DESENHA AQUI, e o lugar importa.
  //
  // Ele estava no FIM desta funcao, depois do `return` de "tocando limpo" logo
  // abaixo. Enquanto ele nao mexia nos controles, tudo bem — havia barra na
  // tela, `a` era alto e o return nao disparava. Quando ele passou a recolher
  // os controles para ocupar o rodape sozinho, passou a se apagar: `a` caia a
  // zero, a funcao voltava antes da ultima linha e o painel nunca era
  // desenhado. O video encolhia (isso mora em player_update) e o que sobrava
  // era tela preta — os dois sintomas relatados, o "pisca e nao aparece" ao
  // abrir pelo botao e o "diminuiu mas ficou tudo preto" nos creditos, eram
  // este mesmo return.
  //
  // BASE NA MARGEM INFERIOR: com o video recuado, o painel ocupa o espaco que
  // se abriu. Ancorar acima da barra desperdicaria a faixa que o recuo existe
  // para criar.
  posplay_draw(now, NV_SCREEN_H - PLR_PAD_Y);

  // GUIA PARENTAL, canto superior esquerdo (.player-parental-guide).
  //
  // MOVIDO PARA ANTES DO RETORNO DE "TOCANDO LIMPO" (issue #31, "it needs me
  // to toggle the player menu to see it"). Este bloco inteiro morava depois
  // do `if (a <= 0.005f) return;` abaixo — o MESMO retorno que ja tinha
  // prendido o painel de pos-reproducao (ver o comentario dele, logo acima).
  // `a` e o alpha da OSD (anim * entrada) e cai a zero assim que os controles
  // terminam de sumir, poucos segundos depois de abrir o titulo; a guia usa
  // seu PROPRIO relogio (pgSince/entrada/saida, nada de `anim`) mas dependia
  // do mesmo `return` antecipado so por estar depois dele no arquivo. Sem
  // mexer no menu a OSD nunca fica de pe por tempo nenhum e a funcao nunca
  // chegava a esta linha; abrir e fechar o menu uma vez bastava para o `a`
  // ficar alto o suficiente numa passada e o painel finalmente desenhar. Os
  // diagnosticos `[pg] abriu`/`[pg] derrubado` (abaixo) continuavam mudos
  // porque pgSince so e escrito aqui dentro — a funcao nunca alcancava esta
  // linha para escrever nada.
  //
  // Aqui havia um selo de classificacao com o GENERO do titulo ao lado, que
  // nao existe no app web — genero nao e advertencia de conteudo, e "Drama"
  // dentro de um selo laranja se le como aviso. O web mostra ate cinco linhas
  // "Categoria · Gravidade" vindas do guia parental do IMDb, com uma barra
  // vertical de 6px na cor de destaque encostada a esquerda.
  //
  //   .player-parental-guide  left 64, top 48
  //   .player-parental-line   6 de largura, raio 3, altura = a da lista
  //   .player-parental-list   padding-left 20, gap 4
  //   .player-parental-item   36 de altura
  //   rotulo 22/600 branco 85% · separador 22/400 branco 40% ·
  //   gravidade 22/400 branco 50%
  //
  // TEMPO PROPRIO, e nao o alpha do OSD. Esta guia e um AVISO DE ABERTURA: diz
  // o que o filme contem antes de a cena comecar a valer. Presa ao OSD ela
  // reaparecia toda vez que o dono mexia no controle, no meio do filme, quando
  // a informacao ja nao serve para nada — "ele deveria so aparecer animado no
  // inicio do filme e depois nao deveria aparecer mais".
  //
  // Conta de startImage (o primeiro quadro com imagem, nao a abertura da
  // tela): entra escalonada linha a linha, fica PG_SEG_VISIVEL e sai. Depois
  // disso nao volta nesta reproducao.
  {
    int np = parental_n();
    // A JANELA COMECA QUANDO A RESPOSTA CHEGA, e nao no primeiro quadro.
    //
    // Era `tg < PG_SEC_TOTAL`, com tg contado do primeiro quadro: sete
    // segundos. A consulta a api.tiffara.com tem timeout de OITO. Numa rede
    // comum ela chega depois de a janela ter fechado, e os selos nunca
    // aparecem — sem erro, sem nada na tela. E a metade lenta do relato do
    // rawldon (#31): "sometimes the badges appear correctly, but most of the
    // time they are missing". A outra metade era o pedido descartado quando
    // outro estava em voo (ver parental.c).
    //
    // O teto de PG_LIMIT_SEC segura a intencao original: isto e um aviso do
    // COMECO do filme. Se a resposta demorar mais do que isso, quem esta
    // assistindo ja passou do ponto em que um aviso faz sentido, e ele nao
    // entra mais.
    float tg = startImage ? (float)(now - startImage) / 1000.0f : -1.0f;
    // POR QUE ELE ABRIU, E POR QUE FECHOU. Issue #31 na segunda rodada: "I can
    // sometimes see the advisory line for only a fraction of a second, and then
    // it disappears". Com so o "[parental] -> N linhas" nao da para separar as
    // tres causas — a guia nunca chegou, chegou e a janela ja tinha fechado, ou
    // chegou, abriu e algo a derrubou antes dos sete segundos. Uma linha por
    // abertura e uma por fechamento, nunca por quadro.
    if (np > 0 && tg >= 0.0f && !pgSince && tg < PG_LIMIT_SEC) {
      pgSince = now;
      printf("[pg] opened: %d badges, %.1fs after the image\n", np, tg);
      fflush(stdout);
    }
    if (np < 1 && pgSince) {
      // Caiu a zero COM O PAINEL NO AR. So parental_request zera nLines, e ele
      // so zera quando o imdb pedido muda — ou seja, alguem trocou de titulo
      // por baixo desta reproducao.
      printf("[pg] dropped: the tab reset with the panel up (%.1fs of %.1f)\n",
             (float)(now - pgSince) / 1000.0f, PG_SEC_TOTAL);
      fflush(stdout);
    }
    if (np < 1) pgSince = 0;
    if (np > 0 && pgSince &&
        (float)(now - pgSince) / 1000.0f < PG_SEC_TOTAL) {
      tg = (float)(now - pgSince) / 1000.0f;
      float out2 = anim_clamp((PG_SEC_TOTAL - tg) / PG_SEC_OUT, 0.0f, 1.0f);
      float lin = PG_LINE_H, gap = PG_LINE_GAP;
      float alt = np * lin + (np - 1) * gap;
      float y0 = PLR_PAD_Y;
      // A barra so cresce depois que a primeira linha entrou, senao ela aparece
      // sozinha apontando para o vazio.
      float eB = anim_clamp((tg - 0.10f) / 0.34f, 0.0f, 1.0f);
      eB = 1.0f - (1.0f - eB) * (1.0f - eB);
      float fr, fg, fb;
      colorFocusPlayer(&fr, &fg, &fb);
      { GfxRect bar = { PLR_PAD_X, y0, PG_BAR_W, alt * eB };
        if (eB > 0.01f)
          gfx_color(bar, 0.5f * (PG_BAR_W / (alt * eB)),
                  fr, fg, fb, entry * out2); }
      float xt = PLR_PAD_X + PG_BAR_W + PG_LIST_PADX;
      for (int i = 0; i < np; i++) {
        float yl = y0 + i * (lin + gap);
        float ts = anim_clamp((tg - 0.18f - i * 0.10f) / 0.30f, 0.0f, 1.0f);
        float ee = 1.0f - (1.0f - ts) * (1.0f - ts);   // desaceleracao
        float ag = entry * out2 * ee;
        float dx = (1.0f - ee) * 18.0f;                // entra deslizando da esquerda
        TxtLine lr, ls, lg;
        float cy, x;
        if (ag <= 0.004f) continue;
        lr = txt_line(TXT_PG_LABEL, parental_label(i), 255, 255, 255, 255);
        ls = txt_line(TXT_PG_GRAV, "\xc2\xb7",
                       (int)(fr * 255.0f + 0.5f),
                       (int)(fg * 255.0f + 0.5f),
                       (int)(fb * 255.0f + 0.5f), 255);
        lg = txt_line(TXT_PG_GRAV, parental_gravity(i), 255, 255, 255, 255);
        cy = yl + (lin - lr.h) * 0.5f;
        x  = xt - dx;
        txt_draw_alpha(lr, x, cy, ag * 0.85f);  x += lr.w;
        txt_draw_alpha(ls, x, yl + (lin - ls.h) * 0.5f, ag * 0.40f); x += ls.w;
        txt_draw_alpha(lg, x, yl + (lin - lg.h) * 0.5f, ag * 0.50f);
      }
    }
  }

  float a = anim * entry;
  // O que NAO e barra nem tempo (titulo, meta, botoes, relogio, selos, veu de
  // cima) segue `ac`: some na busca so com a barra (#128).
  float ac = a * full;
  if (pointerNoPlayer())
    pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, pointerWake, pointerPlayPause, 0, 0);
  drawStatsPlayer();
  // O botao de pular fica POR CIMA dos degrades e dos controles: desenhado
  // antes deles, o veu de 400px do rodape o afogava assim que a barra subia —
  // era o "aparece e some" do relato. Sem controles ele e a unica coisa na tela.
  if (a <= 0.005f) {
    // O chrome pode estar completamente recolhido enquanto a legenda ainda
    // e conteudo do filme. Desenha-la antes do retorno preserva ASS/SRT/VTT
    // durante a maior parte da reproducao, quando a barra nao esta na tela.
    drawSubtitleExternal();
    drawActionsEpisode(); return;
  }   // tocando limpo

  // Dois degrades, como no web: .player-controls-gradient-top (150px, 0.7 -> 0)
  // e .player-controls-gradient-bottom (200px, 0 -> 0.8). O de baixo sustenta o
  // titulo e a barra; o de cima existe porque os selos e a classificacao ficam
  // no alto e sem ele sumiriam sobre cena clara. Ambos acompanham a animacao
  // dos controles: fixos, deixariam sombra permanente em toda cena.
  GfxRect veil = { 0, NV_SCREEN_H - PLR_GRAD_LOW, NV_SCREEN_W, PLR_GRAD_LOW };
  // GFX_VEIL_LOW e nao GFX_VEIL: aquele escurece tambem a ESQUERDA (feito para
  // o hero da home) e deixava o canto superior esquerdo deste retangulo escuro
  // com o direito transparente — a borda entre os dois lia como uma placa.
  // Na busca so com a barra o veu de baixo fica mais leve: sustenta o tempo
  // sem escurecer o rodape do video que a pessoa esta procurando.
  gfx_rect(veil, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, 0.86f * a * (0.5f + 0.5f * full));
  { GfxRect top = { 0, 0, NV_SCREEN_W, PLR_GRAD_TOP };
    gfx_rect(top, 0, GFX_VEIL_TOP, 0, 0, 0, 0.0f, 0, 0, 0, 0.70f * ac); }

  /*
   * Legenda e conteudo, enquanto o degrade e chrome do player. Ela precisa
   * ficar acima dele: caso contrario um ASS amarelo ou vermelho recebe a
   * opacidade preta dos controles e parece oliva/marrom nas capturas com a
   * barra aberta. Mantemos esta chamada antes dos textos dos controles para
   * que a legenda continue abaixo dos botoes quando o usuario os revela;
   * quando o chrome some, o retorno acima ja desenhou a legenda sozinha.
   *
   * HDR DIMMING (1.6.24) multiplies everything drawn so far at the end of
   * this function. With the subtitles lifted clear of the controls they are
   * drawn AFTER that pass instead, so they keep their own level (and their
   * own "dimmer subtitles" setting) rather than changing as the bar shows.
   */
  int hdrUi = withVideo && controlsHdr();
  int subAfter = hdrUi && settings_subtitle_up();
  if (!subAfter) drawSubtitleExternal();

  // O bloco inteiro desliza junto: titulo, barra e icones sao UM objeto que
  // sobe. Animar cada linha por conta propria produz um escalonamento que o
  // aparelho nao tem.
  // O deslize acompanha as DUAS coisas: o OSD aparecendo/sumindo (`anim`) e a
  // TELA abrindo (`entrada`). Antes so o primeiro entrava aqui, entao abrir o
  // player era um fade seco — os controles nasciam no lugar final, so que
  // transparentes. Com a abertura tambem deslizando, o bloco entra de baixo e a
  // tela deixa de "piscar" para o estado final.
  //
  // A curva da abertura e uma desaceleracao (1-(1-t)^3) e nao a mola crua: a
  // mola passa do ponto e volta, e num bloco de 200px de altura esse repique le
  // como tremida.
  float eEnt  = 1.0f - (1.0f - entry) * (1.0f - entry) * (1.0f - entry);
  float down = (1.0f - anim) * PLR_SLIDE
              + (1.0f - eEnt) * PLR_SLIDE * 1.8f;

  // Ancoragem de baixo para cima, na ordem da coluna .player-controls-bottom do
  // web lida ao contrario: a fileira de botoes encosta na margem inferior, a
  // barra fica 16px acima dela e a meta 12px acima da barra. A margem e
  // --player-controls-y (48), nao a margem geral do app.
  float yRowTop = NV_SCREEN_H - PLR_PAD_Y - PLR_BTN_D - 30.0f + down;
  float cyButtons = yRowTop + PLR_BTN_D * 0.5f;
  float yBar   = yRowTop - PLR_GAP_ROW - PLR_TIME_H
                 - PLR_TIME_GAP - PLR_RAIL_H;

  // --- barra de progresso ---
  // A barra ocupa a largura util inteira, entre as margens do player. A
  // bolinha na ponta indica a posicao de reproducao ou a posicao em foco.
  // DE PONTA A PONTA: encosta nas duas bordas da tela. Com margem ela lia como
  // um componente solto no meio do rodape; encostada, ela e a borda do video.
  float bx = PLR_MARGIN, bw = NV_SCREEN_W - PLR_MARGIN * 2.0f;
  // MARGEM DE SEGURANCA para o CONTEUDO (titulo, meta, botoes, relogio).
  //
  // O trilho continua de ponta a ponta de proposito — encostado, ele le como a
  // borda do video. O que nao pode encostar e o TEXTO: em x=0 ele cai na zona
  // que a TV corta por overscan, e o dono viu o titulo e o tempo cortados nas
  // duas beiradas. Sao dois papeis diferentes que estavam compartilhando o
  // mesmo x so porque nasceram juntos.
  //
  // 96 e a mesma margem lateral da pagina de titulo (NV_DETP_X, o
  // --tv-safe-gutter-width do web), entao o player deixa de ser o unico lugar
  // do app com uma regra propria de borda. Fica como constante local porque
  // player.c nao inclui detail.h — e nao deve incluir so por um numero.
  float cx = bx;
  float cw = bw;
  int aboutBar = pointerNoPlayer() && pointer_y() >= yBar-14.0f &&
                   pointer_y() <= yBar+PLR_RAIL_H_FOCUS+14.0f &&
                   pointer_x() >= bx && pointer_x() <= bx+bw;
  int trackPreview = !ehChannel() && (scrubbing || aboutBar ||
                    (!pointerNoPlayer() && (Sint32)(previewUntil-now)>0));
  if(trackPreview) {
    GfxRect r=seekr_view_rail(yBar);bx=r.x;bw=r.w;
    ac=0; // a busca ocupa o lugar do titulo e dos botoes de transporte
  }

  float frac = ehChannel()
             ? fracChannel()
             : (durationSec > 0.0f ? anim_clamp(posSec / durationSec, 0.0f, 1.0f) : 0.0f);
  // Com foco o trilho engorda de 6 para 10 e clareia de 0.30 para 0.45, e ele
  // cresce para BAIXO a partir da mesma linha de base — subir moveria tambem a
  // meta e o titulo, que estao ancorados nela.
  // O trilho cresce para BAIXO a partir da mesma linha de base — subir moveria
  // tambem o titulo, que esta ancorado nela.
  float hRail = trackPreview ? 6.0f : barFocus ? PLR_RAIL_H_FOCUS : PLR_RAIL_H;
  if (!trackPreview) hRail += (PLR_RAIL_H_FOCUS + 6.0f - hRail) * seekGrows;
  GfxRect rail = { bx, yBar, bw, hRail };
  float fr, fg, fb;
  colorFocusPlayer(&fr, &fg, &fb);
  if(!trackPreview)gfx_color(rail, PLR_RAIL_R, 1, 1, 1, (barFocus ? 0.45f : 0.30f) * a);
  // A area clicavel da barra e mais alta que o trilho de 4-8 px: um fio desse
  // tamanho nao se acerta com a mao no ar.
  barPtrX = bx; barPtrW = bw;
  if (pointerNoPlayer() && a > 0.3f)
    pointer_target(bx, yBar - 14.0f, bw, hRail + 28.0f, pointerBar, pointerFetch, 0, 0);
  float markerFrac = aboutBar && !ehChannel()
                      ? anim_clamp((pointer_x()-bx)/bw,0,1) : frac;
  GfxRect walked = { bx, yBar, bw * markerFrac, hRail };
  // O buffer do pipeline, entre o andado e o fim: e o que mostra que o video
  // esta a frente do relogio. Sem dado do pipeline o segmento nao existe —
  // inventar "quase todo carregado" seria pior que a barra simples. No web ele
  // e a MESMA cor do preenchimento a 0.35 (.player-progress-buffered).
  if(!trackPreview) {
  { float bufFrac = (!ehChannel() && durationSec > 0.0f) ? anim_clamp(video_buffer_end() / durationSec, 0.0f, 1.0f) : 0.0f;
    if (bufFrac > markerFrac + 0.004f) {
      GfxRect buf = { bx + bw * markerFrac, yBar, bw * (bufFrac - markerFrac), hRail };
      gfx_color(buf, PLR_RAIL_R, PLR_FILL_C, PLR_FILL_C, PLR_FILL_C, 0.35f * a);
    } }
  // Meio pixel ja conta: com o teste em 1.0 o inicio do filme nao desenhava
  // nada, e a barra parecia so comecar a andar depois de um tempo.
  if (walked.w > 0.5f)
    gfx_color(walked, PLR_RAIL_R, fr, fg, fb, a);
  // Disco claro e miolo de acento: o marcador precisa continuar distinto do
  // preenchimento da barra na TV, mesmo quando ambos usam a mesma cor viva.
  {
    float mx=bx+bw*markerFrac, my=yBar+hRail*.5f;
    float d=((barFocus || scrubbing || aboutBar) ? 36.0f : 28.0f) + 8.0f*seekGrows;
    const float border=3.0f;
    gfx_color((GfxRect){mx-d*.5f-border,my-d*.5f-border,d+2*border,d+2*border},
            .5f,0,0,0,.82f*a);
    gfx_color((GfxRect){mx-d*.5f,my-d*.5f,d,d},
            .5f,.98f,.98f,.98f,a);
    gfx_color((GfxRect){mx-5.0f,my-5.0f,10.0f,10.0f},
            .5f,fr,fg,fb,a);
  }

  }

  // Filme: somente nome. Serie: nome seguido de T/E e titulo do episodio.
  // O arquivo e o provedor pertencem a folha de fontes, nao ao transporte.
  float yMetaBase = yBar - PLR_GAP_BAR;
  if (ehChannel()) {
    // Canal: no lugar do "T/E · episodio" vai a programacao — o que esta no
    // ar e o que vem depois, que e a parte do guia que interessa enquanto
    // toca. A mesma informacao que o overlay abre com BAIXO.
    char l1[300], l2[300];
    linesChannel(l1, sizeof l1, l2, sizeof l2);
    { TxtLine le = txt_line_cut(TXT_PLR_BODY, l1, 218,220,224,255, cw*.67f);
      yMetaBase -= le.h;
      txt_draw_alpha(le, cx, yMetaBase, ac);
      yMetaBase -= 6; }
    if (l2[0]) {
      TxtLine l2t = txt_line_cut(TXT_PG_END, l2, 160,162,170,255, cw*.67f);
      yMetaBase -= l2t.h;
      txt_draw_alpha(l2t, cx, yMetaBase, ac);
      yMetaBase -= 6;
    }
  } else if (lineEp[0]) {
    TxtLine le=txt_line_cut(TXT_PLR_BODY,lineEp,218,220,224,255,cw*.67f);
    yMetaBase-=le.h;
    txt_draw_alpha(le,cx,yMetaBase,ac);
    yMetaBase-=6;
  }
  // 1.6: format pills between the title and the episode line / bar.
  if (!ehChannel() && !statsVisible && video_width() > 0) {
    yMetaBase -= 6.0f;
    drawBadges(cx, yMetaBase, ac);
    yMetaBase -= 42.0f + 12.0f;
  }

  // No Enhanced webOS o logo ocupa o lugar do titulo quando existe; o nome em
  // texto e a reserva durante o carregamento ou para filmes sem key art.
  float topCluster = yMetaBase;   // top of the title/logo, for the subtitle lift
  { const char *brand = c ? hero_art_logo_session(c) : NULL;
    GLuint logo = brand ? tex_get_larg_any(brand, 480) : 0;
    if (logo) {
      float ar = tex_aspect(brand), w = 480.0f, h = ar > 0.0f ? w / ar : 96.0f;
      if (h > 96.0f) { h = 96.0f; w = h * ar; }
      topCluster = yMetaBase - h;
      gfx_rect((GfxRect){cx, yMetaBase - h, w, h}, logo,
               tex_brand_dark(brand) ? GFX_BRAND : GFX_TEXT,
               0, 0, 0, 0, .95f, .95f, .97f, ac);
    } else {
      const char *name_str = channelSession ? (itemChannel.title_text[0] ? itemChannel.title_text : "Channel")
                                     : (c && c->title_text[0]) ? c->title_text : "Playing";
      TxtLine lt = txt_line_cut(TXT_PLR_TITLE, name_str, 255, 255, 255, 255,
                                    cw - 520.0f);
      txt_draw_alpha(lt, cx, yMetaBase - (float)lt.h, ac);
      topCluster = yMetaBase - (float)lt.h;
    } }
  // HOW FAR THE SUBTITLES MUST RISE (at rest: `desce` taken out, so the
  // target does not slide with the controls' own entrance). Whole cluster:
  // above the title/logo. Bar only (seek with the controls hidden): above the
  // bar and its time bubble. Seek preview strip: above the thumbnails.
  { float topBar = yBar - down - (trackPreview ? 270.0f + 90.0f : 28.0f + 44.0f);
    float top = topBar + ((topCluster - down) - topBar) * (trackPreview ? 0.0f : full);
    float baseSub = NV_SCREEN_H * .92f - (subStyle.pos2 - 5) * 4.32f;
    float missing = baseSub - (top - 24.0f);
    subUpTarget = missing > 0.0f ? missing : 0.0f; }

  // 1.6 ROW: one line of round glass buttons under the bar, transport on the
  // left and the rest on the right. The focused one opens into a pill with
  // its name, like 1.6 ("Back 10 s", "Up next", "Sources"...).
  {
    int vis[PLR_NBTNS], n = controlsVisible(vis), startDir = n;
    float larg[PLR_NBTNS], totalDir = 0.0f;
    for (int j = 0; j < n; j++) if (vis[j] >= PLR_GROUP_DIR) { startDir = j; break; }
    for (int j = 0; j < n; j++) {
      int id = vis[j], sel = button == id && !barFocus && !panelSide;
      float wp = widthPill(labelButton(id));
      larg[j] = PLR_BTN_D + (wp - PLR_BTN_D) * (sel ? anim_smooth(focusB[id]) : 0.0f);
      if (j >= startDir) totalDir += larg[j] + (j > startDir ? PLR_BTN_GAP : 0.0f);
    }
    float px = cx;
    for (int j = 0; j < n; j++) {
      int id = vis[j], sel = button == id && !barFocus && !panelSide;
      float w = larg[j], lum = sel ? PLR_INK : 1.0f;
      float opens = w > PLR_BTN_D + 4.0f ? (w - PLR_BTN_D) / (widthPill(labelButton(id)) - PLR_BTN_D) : 0.0f;
      float mid;
      if (j == startDir) px = cx + cw - totalDir;
      buttonPill(px, cyButtons, w, focusB[id], ac, sel);
      if (pointerNoPlayer() && ac > 0.3f)
        pointer_target(px, cyButtons - PLR_BTN_D * 0.5f, w, PLR_BTN_D,
                      pointerButton, pointerClickButton, id, 0);
      mid = px + PLR_BTN_D * 0.5f;
      if (id == PLR_PLAY) iconPlayPause(mid, cyButtons, ac, is_playing, lum);
      else iconFile(mid, cyButtons, ac, lum, iconButton(id), 30.0f);
      if (opens > 0.02f) {
        int ink = (int)(lum * 255.0f);
        float xt = px + PLR_BTN_D - 8.0f;
        TxtLine l = txt_line(TXT_PG_CLOCK, labelButton(id), ink, ink, ink, 255);
        gfx_crop(xt, cyButtons - PLR_BTN_D * 0.5f, px + w - xt - 18.0f, PLR_BTN_D);
        txt_draw_alpha(l, xt, cyButtons - (float)l.h * 0.5f, ac * opens);
        gfx_no_crop();
      }
      px += w + PLR_BTN_GAP;
    }
    // The way to the audio and subtitle sheet, under the row, as on 1.6.
    { TxtLine l = txt_line(TXT_CAPTION2, i18n("Audio and subtitles"), 236, 238, 242, 255);
      float iw = 26.0f, total = iw + 8.0f + l.w, x0 = (NV_SCREEN_W - total) * 0.5f;
      float y = cyButtons + PLR_BTN_D * 0.5f + 12.0f;
      gfx_icon((GfxRect){ x0, y + (l.h - iw) * 0.5f, iw, iw }, "plr_chevron-down",
                0.93f, 0.94f, 0.95f, ac);
      txt_draw_alpha(l, x0 + iw + 8.0f, y, ac); }
  }
  drawPanelSide(a);

  // Os dois tempos ficam abaixo da barra no webOS; o restante tem sinal
  // negativo. Ao vivo so mostra o estado, porque nao ha duracao de arquivo.
  if(!trackPreview) {
    char dec[24], rest[24];
    if (ehChannel()) {
      snprintf(dec, sizeof dec, "%s", i18n("LIVE"));
      rest[0] = 0;
    } else {
      fmtTime(dec, sizeof dec, posSec, 0);
      fmtTime(rest, sizeof rest, durationSec - posSec, 1);
    }
    float ty = yBar + hRail + PLR_TIME_GAP;
    TxtLine left = txt_line(TXT_PG_CLOCK, dec, 230, 235, 241, 255);
    txt_draw_alpha(left, cx, ty, a);
    if (rest[0]) {
      TxtLine dir = txt_line(TXT_PG_CLOCK, rest, 230, 235, 241, 255);
      txt_draw_alpha(dir, cx + cw - dir.w, ty, a);
    }
  }

  if(trackPreview) {
    if(scrubbing || aboutBar) {
      previewSec=durationSec*markerFrac;
      previewUntil=now+PLR_PREVIEW_MS;
    }
    SeekrPreview frames[SEEKR_PREVIEWS];
    seekr_track(previewSec,frames);
    seekr_view_draw(frames,previewSec,durationSec,yBar,a,fr,fg,fb,seekGrows);
    { GfxRect r = seekr_view_rail(yBar);
      float f = durationSec > 0.0f ? anim_clamp(previewSec / durationSec, 0.0f, 1.0f) : 0.0f;
      drawDelta(r.x + r.w * f, yBar - 28.0f, r.x, r.x + r.w, a, fr, fg, fb, now); }
  } else if (!ehChannel()) {
    float f = durationSec > 0.0f ? anim_clamp(posSec / durationSec, 0.0f, 1.0f) : 0.0f;
    drawDelta(bx + bw * f, yBar - 28.0f, cx, cx + cw, a, fr, fg, fb, now);
  }

  // Selos de formato no alto a direita. Vem do FLUXO, nao de constante: os
  // dois estavam fixos e anunciavam Dolby Vision em arquivo HDR10 e Atmos em
  // faixa estereo. Selo que mente e pior que selo ausente, porque e nele que o
  // dono confia para saber se pegou a versao boa.
  if (!statsVisible) {
    // RELOGIO e "Termina as", que sao o que o web poe neste canto
    // (.player-controls-top, playerScreen.js:5846). Os selos de qualidade sao
    // acrescimo do port e passam a ficar ABAIXO deles, nao no lugar.
    //
    //   .player-clock    26/600 branco 96%
    //   .player-ends-at  20/400 branco 78%, logo abaixo
    float yRel = PLR_PAD_Y + down;
    {
      time_t nowT = time(NULL);
      struct tm lt;
      char hour[8], end_pos[32];
      localtime_r(&nowT, &lt);
      strftime(hour, sizeof hour, "%H:%M", &lt);
      { double missing = durationSec - posSec;
        time_t t2 = nowT + (time_t)(missing > 0.0 ? missing : 0.0);
        struct tm lf; char h2[8];
        localtime_r(&t2, &lf);
        strftime(h2, sizeof h2, "%H:%M", &lf);
        // i18n NO FORMATO: frase montada nao casa com chave. Escapou da
        // primeira varredura do issue #12 porque o "a" com crase esta escrito
        // como \xc3\xa0 e o literal esta partido em dois — a busca por palavra
        // acentuada nao encontrava nenhum dos dois pedacos.
        snprintf(end_pos, sizeof end_pos, i18n("Termina \xc3\xa0" "s %s"), h2); }
      TxtLine lh = txt_line(TXT_PG_CLOCK, hour, 255, 255, 255, 255);
      TxtLine lf = txt_line(TXT_PG_END, end_pos, 255, 255, 255, 255);
      txt_draw_alpha(lh, NV_SCREEN_W - PLR_PAD_X - lh.w, yRel, ac * 0.96f);
      txt_draw_alpha(lf, NV_SCREEN_W - PLR_PAD_X - lf.w, yRel + lh.h + 2.0f,
                         ac * 0.78f);
      yRel += lh.h + 2.0f + lf.h;
    }

  }

  // POR CIMA DE TUDO: o painel de pos-reproducao e o mais recente na tela.
  // Ancorado pela MESMA base do painel de pausa, para nao cair sobre a barra.

  // O BOTAO DE PULAR TAMBEM COM OS CONTROLES EM PE. Ate aqui ele so era
  // desenhado no ramo "tocando limpo" (a <= 0.005, acima) — com os controles na
  // tela ele sumia, mas CONTINUAVA COM O FOCO: qualquer seta dentro da abertura
  // sobe os controles com skipFocus = 1, e o OK seguinte pulava a abertura sem
  // botao nenhum a vista. Visto na C9 em 22/09 (S1E2 de Imperfect Women: o OK
  // que devia pausar deu "seek para 149s", o fim da abertura). A posicao ja
  // acompanha `anim` (sobe acima dos controles), era so a chamada que faltava.
  if(!trackPreview)drawActionsEpisode();
  // Continuous with `a`: no step in brightness as the controls fade in/out.
  if (hdrUi) gfx_multiply(screen, 1.0f - (1.0f - PLR_HDR_UI) * a);
  if (subAfter) drawSubtitleExternal();
}
