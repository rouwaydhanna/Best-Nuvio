// Playback screen, in the format of OUR WEB APP.
//
// The reference changed: this legacy variant follows the web app's player (the
// #playerUiRoot block in css/components.css), not the Apple TV app's that the
// nuvio-native prototype draws. What came from there is the MECHANICS — focus
// spring, auto-hide, pipeline hole — because that part is not a matter of
// style. The arrangement and the measures are the web's, annotated one by one below.
//
// webOS Enhanced separates the playback actions into pills in the bottom
// left corner and the quick actions in the right corner above the bar. The elapsed time
// and the remaining time sit below the bar, and the title logo replaces the text
// when it is already loaded.
//
// There are three behaviors observed on the device, and each one changes the
// whole drawing:
//
//   1. While playing, the screen is ONLY the frame. Zero interface. No residual
//      bar, no corner clock — what appears over the image when
//      nobody asked is noise.
//   2. Any direction on the D-pad RAISES the controls from the base. They don't
//      blink in: they come in with a spring, sliding from below, along with the veil.
//   3. Left idle for a few seconds, they disappear on their own — but not while the video
//      is paused. Paused without controls the user is left staring at a
//      frozen frame without knowing what happened.
#include "player.h"
#include "dados.h"
#include "progresso.h"
#include "trailer.h"
#include "linguas.h"
#include "idioma.h"
#include "posplay.h"
#include "extras.h"
#include "video.h"
#if defined(__APPLE__) && defined(NV_MAC_VIDEO)
#include "video_mac.h"
#endif
#include "faixas.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "catalogo.h"
#include "artehero.h"
#include "corviva.h"

// THE TIZEN SHELL NEEDS TO KNOW IF THE PLAYER IS ON SCREEN. tools/tizen-shell.html
// translates the Samsung remote's media keys (play/pause, stop, forward,
// back) into the keys this file already understands — and may only do so
// while the player exists. Outside it, play/pause would become "OK" on top of whatever
// was in focus, including a menu item that marks things as watched. A
// stray OK once did exactly that on the owner's account (#36). The notice is
// given on the THREE transitions of `aberto`, and only on them: nothing per frame.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
static void avisarCascaAberto(int v) { EM_ASM({ window.nvPlayerAberto = $0; }, v); }
#else
static void avisarCascaAberto(int v) { (void)v; }
#endif
#include "trakt.h"
#include "sync.h"
#include "parental.h"
#include "episodios.h"
#include "streams.h"
#include "badges.h"
#include "legenda.h"
#include "legsync.h"
#include "assrender.h"
#include "mkvass.h"
#include "relogio.h"
#include "intro.h"
#include "seekr.h"
#include "visto.h"     /* end of episode/movie for Simkl and account */
#include "vistoep.h"   /* the "watched" check in the episode list (issue #100) */
#include "pausao.h"
#include "home.h"
#include "descoberta.h"
#include "guia.h"
#include "epg.h"
#include "ajustes.h"
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>   // strcasecmp, to compare the pipeline's hdrType
#include <math.h>
#include "ponteiro.h"

// How long the controls stay up without receiving a key. Measured by eye on the
// device: close to 4s. Less than that and the user loses the bar in the middle of
// a read; much more and the interface disappears too late and gets in the way of the scene.
#define PLR_ESCONDE_MS   4000u
// 10s skip of forward/back. It's the Apple remote's step, and it only
// counts with the controls up: blindly, an arrow would be an invisible jump.
#define PLR_SALTO_SEG    10.0f
// HELD SEEK: the step grows while the key keeps repeating. Without
// this, crossing half an hour of movie at 10 s per tap is 180 taps — that was the
// complaint. The steps double and stop at 120 s: more than that and it's impossible to stop
// where you want, because each repeat jumps more than the person can read.
#define PLR_SALTO_D1      6     // repeticoes ate 30 s
#define PLR_SALTO_D2     14     // ate 60 s
#define PLR_SALTO_D3     26     // ate 120 s
// With no key for this long, the seek ends: sends the position to the pipeline and
// resumes. 420 ms is greater than the remote's repeat interval (which on the C9
// is close to 100 ms) and less than the reaction time of someone who let go on
// purpose.
#define PLR_SCRUB_FIM_MS  420u
// The jump is confirmed right after the key stops, but the image needs to
// stay long enough for the person to recognize the chosen frame.
#define PLR_PREVIA_MS    2800u
// Fallback duration, in seconds, for when the catalog's `meta` carries no
// movie time (series carry "3 temporadas", which is not a duration of anything).
// 1h54 is just a plausible number so the layout has something to show — as soon as the
// real video comes in, the duration comes from the decoder and this constant dies.
#define PLR_DUR_PADRAO   (114.0f * 60.0f)
// Geometry of the controls block, from bottom to top. Everything anchored to the BASE
// of the screen: it's the one that doesn't move when the block slides in.
// ---------------------------------------------------------------------------
// MEASURES OF THE WEB APP'S PLAYER
//
// This screen no longer follows the Apple app's player: it follows our web app, which
// is the reference of this legacy variant. The values are the CSS's resolved at
// 1920x1080, which is where the app runs — in the file they are min(Xvw, Ypx) and the TV
// always hits the cap. The origin of each one is annotated so it can be checked.
//
// The webOS override in components-60.css defines 64px for buttons, 34px for
// icons, a 6/14px track, a 64px side margin and 48px at the base. We keep
// only the 300/400px gradients that support reading over bright video.
#define PLR_PAD_X         64.0f
#define PLR_PAD_Y         48.0f
// Side margin of the footer content, including the progress track.
#define PLR_MARGEM        64.0f
#define PLR_BTN_D         64.0f
#define PLR_BTN_GAP        8.0f
// The bar gets focus via the D-pad and thickens from 6 to 14px, as on webOS.
// The radius is a fraction of the height in this API: 0.5 represents the CSS capsule.
#define PLR_TRILHO_H       6.0f
#define PLR_TRILHO_H_FOCO 14.0f
#define PLR_TRILHO_R       0.5f
#define PLR_GAP_BARRA     20.0f
#define PLR_GAP_ROW       16.0f
#define PLR_TIME_H        31.0f
#define PLR_TIME_GAP      12.0f
#define PLR_GRAD_BAIXO   400.0f
#define PLR_GRAD_TOPO    300.0f
// #f5f5f5 = --secondary-color, which is what fills the bar on the web.
#define PLR_FILL_C      (245.0f / 255.0f)

#define PLR_ICONE_H       34.0f
// How far the block slides down when hidden. Small on purpose:
// what makes the movement read is not the distance, it's the spring plus the fade.
#define PLR_DESLIZE       46.0f
// Parental guide (.player-parental-*): bar of 6, list indented 20, line of
// 36 with a gap of 4. They don't go through the x2 conversion of the ATV block — the base rule
// isn't redone there.
#define PG_BARRA_W         6.0f
// How long the parental guide stays on screen, counting from the first frame with
// an image, and how long the final fade lasts. After that it doesn't come back in this
// playback.
//
// IT WAS SEVEN SECONDS, and the math that justified them measured READING, not frames.
// Seven seconds is enough to read four short lines at 60 fps. On the
// Samsung of the #31 reporter the app was at 1.3-2.6 fps in the bad stretches (see
// #33): the staggered entrance alone takes ~1 s, and the whole seven seconds
// fit in about TEN drawn frames. For someone in front of the TV that
// is exactly the report — "it appears for a fraction of a second and vanishes".
//
// Twelve seconds don't fix the fps, and that's not what they're here for: they
// make the notice survive a slow device, which is the only thing this
// number can do on its own.
#define PG_SEG_TOTAL      12.0f
// After this the notice no longer comes in: it's a notice from the start of the movie, and the
// answer may arrive late. See the note in the drawing.
#define PG_LIMITE_SEG     45.0f
#define PG_SEG_SAIDA       0.8f
#define PG_LISTA_PADX     20.0f
#define PG_LINHA_H        36.0f
#define PG_LINHA_GAP       4.0f
// The veil became the web's two gradients (PLR_GRAD_TOPO/BAIXO). It exists so the
// text reads over the image — without it, a bright scene erases the title's name.

// Focus order of Enhanced webOS: playback actions and then quick
// actions. The progress bar remains a separate target.
enum { PLR_PLAY, PLR_RESTART, PLR_NEXT, PLR_EPISODIOS,
       PLR_CC, PLR_AUDIO, PLR_FONTES, PLR_ASPECTO, PLR_INFO, PLR_MORE,
       PLR_NBTNS };

// Seek in progress: while it holds, posSeg is the OWNER's and not the pipeline's.
static int    scrubbing, scrubPassos, scrubTocava;
static Uint32 scrubUltimo;
static Uint32 previaAte;
static float  previaSeg;

static int   aberto = 0, saindo = 0, pediuSair = 0;
static int   idx = 0;
static int   tocando = 1;
// Button in focus on the transport row. Starts on PLAY because it's the answer
// that nine out of ten openings want: the finger stops at the center and OK decides.
static int   botao = PLR_PLAY;
// Keeps the last transport action when visiting CC/Audio/Sources. When going down
// from the bar, the D-pad returns to it without forcing a trip across the shortcuts from the left.
static int   botaoTransporte = PLR_PLAY;
static int   maisAcoes = 0, statsVisivel = 0;
// The progress bar is a focus target, as on the web: `.player-progress-shell`
// fattens from 6 to 10px and lightens the track when focused. It stays OUTSIDE the enum
// of buttons because it isn't a button — OK on it doesn't 'press' anything, and
// LEFT/RIGHT changes meaning (seeks, instead of switching focus).
static int   barraFoco = 0;
static int   visivel = 0;          // alvo dos controles (1 = em pe)
static float anim = 0.0f;          // 0..1 seguindo `visivel`, por mola
// ONLY THE BAR (#128). A seek that starts with the controls hidden (#121)
// raises only the track and the time: title, buttons, clock and badges stay out,
// because whoever is looking for a point in the movie is looking at the video, and the rest of the
// interface in front of it "distracts". Any other key (DOWN, OK, UP)
// or the pointer returns the full controls, as before. `cheio` is the spring
// of that rest: 0 with only the bar, 1 with everything.
static int   soBarra = 0;
static float cheio = 1.0f;
static float focoB[PLR_NBTNS];     // focus spring of each button
static float entrada = 0.0f;       // 0..1 fade for opening/closing the screen
static Uint32 ultimoInput = 0;
// Focus on the "Pular abertura/resumo" button. It's a real focus target on the
// web (.player-skip-intro-btn.focused); here it lives ABOVE the bar: UP from the
// bar goes to it, DOWN goes back, OK skips. When the controls wake up with a
// segment in the air the focus is already born on it — it's what the hand does: "up" and OK.
static int skipFoco = 0;
static int trechoPulavel(double *fim);

// The player sits over the image and needs a focus that survives both a bright
// and a dark scene. The configured color is still the source,
// but the core gets the same soft blend used on the other panels: this way the
// control is recognizable without becoming a neon sticker over the movie.
static void corFocoPlayer(float *r, float *g, float *b) {
  float ar, ag, ab, lum, k = 0.74f;
  ajustes_acento(&ar, &ag, &ab);
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static void superficieFocoPlayer(GfxRect r, float raio, float mola, float a) {
  float fr, fg, fb;
  GfxRect luz;
  corFocoPlayer(&fr, &fg, &fb);
  if (mola > 0.01f) {
    luz.x = r.x - r.h * 0.85f; luz.y = r.y - r.h * 0.85f;
    luz.w = r.w + r.h * 1.7f; luz.h = r.h + r.h * 1.7f;
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
             fr, fg, fb, 0.16f * mola * a);
  }
  gfx_cor(r, raio, fr, fg, fb, a);
  gfx_rect(r, 0, GFX_BRILHO_TOPO, raio, 0.20f, 0, 0.5f,
           1, 1, 1, 0.10f * a);
}
// Instant at which the IMAGE started (not the screen opening: between the two
// there is the source search, which can take seconds). Zero while there hasn't been one.
// The parental guide relies on this to appear ONCE, at the start, and vanish.
static Uint32 inicioImagem = 0;
// When the parental guide badges came onto the screen. See the note in the drawing.
static Uint32 pgDesde;
// THE TWO MEDIA VARIABLES. Everything else in the file reads only from here — when the
// real video comes in, they are what the decoder starts to fill.
static int   comVideo = 0;
static int   pedFaixas = 0;
static int   esperandoFonte = 0;   // opened without a URL, waiting for the addon to respond
// Pre-fetch of the ASS subtitle holding the video (see player_definir_fonte): the url
// that goes to the pipeline when it finishes. "" = none.
static char   prebuscaUrl[4096];
static Uint32 prebuscaDesde;
static float posSeg = 0.0f;
// SUBTITLE clock (#92): posSeg is the pipeline's last currentTime, which on the
// C9 arrives every ~200 ms. The subtitle drawn with it moved in steps and on
// average 100 ms behind; relogio.c interpolates between the samples.
static Relogio relLeg;
static double monoSeg(void) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}
static double posLegenda(void) {
  if (!relLeg.temAmostra || scrubbing) return posSeg;
  return relogio_ler(&relLeg, monoSeg());
}
// Credits are skippable too — it's the web's "Skip Outro".
static int trechoPulavel(double *fim) { int tipo; return intro_ativo(posSeg, fim, &tipo); }
static float duracaoSeg = PLR_DUR_PADRAO;
// TheIntroDB's end ZERO means "until the end of the media" (intro.c): aiming at
// fim+0.25 there would be a jump to the START of the file — the target resolves the null.
static double puloDestino(double fim) { return fim > 0.0 ? fim + .25 : duracaoSeg; }

static char linhaEp[220];          // "T1, E1 · <sinopse curta>", montada na abertura

// TV CHANNEL ("channel"/"tv" type): no progress to record, no episode to
// follow, no end — and with the GUIDE as a context menu (DOWN/blue open the
// overlay, CH+/- switch channels).
//
// The item is FROZEN at opening, not re-read from the catalog on every call: discovery
// republishes the whole item vector per row (cat_definir_tudo)
// DURING playback, and the swap makes `idx` point to another title — the
// channel on air became "not a channel", Down went back to just waking the interface and
// the overlay never opened. CatItem is only arrays, the copy is safe.
static int     canalSessao;
static CatItem itemCanal;
// MINI-PLAYER (PiP): the channel left full screen but stays on air in a corner.
// `querMini` is the CH+/- request made inside the PiP: only it keeps the
// miniature on a channel switch — OK on a channel (guide, home) returns to full screen.
static int     mini, querMini;
// MINI IN THE GUIDE (25/09/2026): the same "mini" session, but the destination is the
// guide's 800x450 PREVIEW and not the screen corner, and without a frame, label or
// hint — whoever punches through the surface and draws around it is the guide. It's what makes the
// channel on air go from full screen to the preview (and back) WITHOUT reloading: the
// pipeline is the same, only the rectangle changes. The corner PiP still exists
// outside the guide (channel opened from the home).
static int     miniGuia;
// THE OPEN TITLE IS A COPY, NOT AN INDEX.
//
// `idx` is a position in the catalog, and the catalog is REPUBLISHED during the session
// — account sync, discovery reassembly, collections arriving. After a
// republish the same position points to ANOTHER title, and everything that read
// cat_item(idx) started talking about it: the art and name on the loading screen,
// the target of the source search, and even the PROGRESS RECORDING (which went to the
// wrong title). @rawldon's report was the visible symptom: when switching
// source, the loading screen flashed the art of a previously seen title —
// because player_abrir reopened by the old index.
//
// The channel already had exactly this protection (itemCanal / player_marcar_canal),
// for the same reason. Now EVERY title is copied at opening and the copy is what
// counts; the index is re-resolved by IMDb when someone needs it (see
// idxAtual).
static CatItem itemFixo; static int temFixo;
static const CatItem *item(void) {
  if (canalSessao) return &itemCanal;
  if (temFixo) return &itemFixo;
  return cat_item(idx);
}
// The CURRENT index of the open title: re-resolved by IMDb, because what was
// stored in `idx` may have been shifted by a republish. Falls back to `idx` when
// the title is no longer in the catalog (or has no IMDb).
static int idxAtual(void) {
  if (temFixo && itemFixo.imdb[0]) {
    int i = cat_indice_por_imdb(itemFixo.imdb);
    if (i >= 0) return i;
  }
  return idx;
}
static int ehCanal(void) { return canalSessao; }
const char *player_id_canal(void) { return canalSessao ? itemCanal.imdb : ""; }
// Deterministic marking for whoever ALREADY KNOWS it's a channel (the guide): covers the
// window in which a republish falls between cat_acrescentar and player_abrir
// — the item at the index may already be another when player_abrir reads.
void player_marcar_canal(const CatItem *it) {
  if (!it) return;
  canalSessao = 1;
  itemCanal = *it;
}
static int epT, epE, pedFontes, erroFonte, pedProxT, pedProxE;
// Inside player_abrir: the episode is still the progress one, not the one that will
// play. See the note there — it holds the invalidation of the source list (#101).
static int abrindoSessao;
static int pedGuia, pedZap;   // channel requests: guide overlay / CH+/-
// EPG index of the channel on air, resolved once per opening (-2 = no grid).
static int epgIdx = -1;
// Diagnostic of the next-episode card window. Zeroed on every episode by
// player_definir_episodio: a `static int` inside the function would record the
// FIRST playback of the session and stay silent in all the others — which is
// exactly when the report happens.
static int credAvisado, credFimAvisado;
static double credAvisadoEm;
static int introIdx=-1, introT=-1, introE=-1;
static int retomadaAplicada, retomarPct;
static double retomarSeg;
// "Assistir do comeco" (issue #46): session lock, armed by
// player_do_inicio after player_abrir. It has to survive the REPEATED
// CALLS of player_definir_episodio — one of them fires when the episode
// name arrives late (player_atualizar) and would reassign retomarPct.
static int semRetomada;
int player_indice(void) { return idxAtual(); }
const char *player_linha_episodio(void) { return linhaEp; }
int  player_pediu_guia(void) { int v = pedGuia; pedGuia = 0; return v; }
int  player_pediu_zap(void)  { int v = pedZap;  pedZap  = 0; return v; }
void player_episodio_atual(int *t, int *e) { *t = epT; *e = epE; }
int player_pediu_fontes(void) { int p = pedFontes; pedFontes = 0; return p; }
int player_pediu_proximo(int *t,int *e) {
  if(!pedProxT||!pedProxE)return 0;
  if(t)*t=pedProxT;if(e)*e=pedProxE;pedProxT=pedProxE=0;return 1;
}
const CatEp *player_proximo_episodio(void) {
  const CatEp *melhor=NULL;
  for(int i=0;i<cat_n_episodios(idx);i++) {
    const CatEp *p=cat_episodio(idx,i);if(!p)continue;
    if(p->temporada<epT||(p->temporada==epT&&p->episodio<=epE))continue;
    if(!melhor||p->temporada<melhor->temporada||
       (p->temporada==melhor->temporada&&p->episodio<melhor->episodio))melhor=p;
  }
  return melhor;
}
// THE REASON FOR THE ERROR CARD (issue #112). The card always said "Nao foi
// possivel abrir a fonte / Abra Fontes para escolher outra opcao" — and for a
// channel with no source at all both sentences are false: nothing was opened, and the
// Sources sheet would be empty. In the #112 log (Samsung, id 1647) there were eight
// channels in a row on "nenhuma fonte serve", and the report is "black screen". With the
// reason, the card says WHO answered what ("FrostView TV nao tem fonte para
// este canal agora"). Empty = the generic sentences. Already translated by whoever
// calls; txt_linha tries to translate again, finds no key and leaves it as is.
static char erroTitulo[160], erroDica[160];
void player_erro_fonte(void) {
  esperandoFonte = 0; erroFonte = 1; visivel = 1; tocando = 0; soBarra = 0;
  prebuscaUrl[0] = 0;                // error in the middle of the pre-fetch: the video doesn't come out
  erroTitulo[0] = erroDica[0] = 0;   // an error without a reason doesn't inherit the previous one's
}
void player_erro_fonte_motivo(const char *titulo, const char *dica) {
  player_erro_fonte();
  snprintf(erroTitulo, sizeof erroTitulo, "%s", titulo ? titulo : "");
  snprintf(erroDica, sizeof erroDica, "%s", dica ? dica : "");
}
// THE VIDEO DIDN'T OPEN. It's almost always the source; but when the LS2 hub denied
// the registration (records 1720-1774: PERMISSION in every session) no source
// would open, and "nao foi possivel abrir a fonte" sent the person to switch source
// for nothing. The hint says "may": that restarting/reinstalling fixes it wasn't proven.
static void erroSemVideo(void) {
  if (video_registro_negado())
    player_erro_fonte_motivo(i18n("A TV não deixou o app usar o player de vídeo"),
        i18n("Reiniciar a TV ou reinstalar o app pode resolver."));
  else player_erro_fonte();
}
// Undoes the one above when the source that seemed dead starts delivering again. See the
// note in the channel watchdog in app.c.
void player_limpar_erro_fonte(void) { if (erroFonte) { erroFonte = 0; tocando = 1; } }
// Reads the state for app.c's channel watchdog: a live source that
// failed (or doesn't open by the deadline) should switch to the next one on the list by itself.
int  player_fonte_falhou(void) { return erroFonte; }
// The video pipeline is SHARED: the detail page's trailer plays through it
// too. "The video is delivering" only disproves the error card if the video
// delivering was opened BY THIS player session — see app.c.
int  player_tem_video(void) { return comVideo; }
// Arms AFTER player_abrir + player_definir_episodio: from here on the
// session ignores the saved point, including on late re-calls of
// player_definir_episodio. The recorded progress is NOT erased — starting from
// zero doesn't unmark anything (same rule as the web: startOver only skips the seek).
void player_do_inicio(void) { semRetomada = 1; retomarPct = 0; retomarSeg = 0; }
static void zerarAtrasoLegenda(void);
void player_definir_episodio(int t, int e) {
  const CatItem *c = item();
  int episodioAnteriorT = epT, episodioAnteriorE = epE;
  epT = t; epE = e; linhaEp[0] = 0;
  retomarPct = 0;
  retomarSeg = 0;
  // !canalSessao: a channel has no resume, and if the index has already been remapped the
  // "progress" read there would be from some other title.
  if (c && !canalSessao && !semRetomada && c->progresso > 0 && c->progresso < 90 &&
      (strcmp(c->tipo,"series") || (t==c->temporada && e==c->episodio))) retomarPct=c->progresso;
  if (retomarPct > 0 && c && t > 0 && e > 0) {
    char chave[48]; ProgRegistro r;
    prog_chave(chave, sizeof chave, cat_id_fonte(c), t, e);
    if (prog_por_chave(chave, &r) && r.durSeg <= 1.0 && r.posSeg >= 60.0)
      retomarSeg = r.posSeg;
  }
  // MOVIES ALSO ASK FOR A MARKER, and until now didn't: this line turned the
  // module off and returned. It made sense while the source was api.introdb.app, which
  // is indexed by episode; TheIntroDB answers by imdb alone and returns the
  // movie's credits (see intro.h). Without this, a movie only had the Matroska
  // chapter — and on an MP4, nothing.
  if (!c) { epT = epE = 0; intro_desligar(); seekr_fechar(); return; }
  if (strcmp(c->tipo, "series")) {
    epT = epE = 0;
    if (abrindoSessao) seekr_preparar(c->imdb, c->tmdb, 0, 0);
    if (idx != introIdx || introT || introE) {
      introIdx = idx; introT = introE = 0;
      intro_pedir(c->imdb, 0, 0);
      credAvisado = credFimAvisado = 0; credAvisadoEm = 0;
    }
    return;
  }
  if (epT < 1) epT = c->temporada > 0 ? c->temporada :
                         c->temporadaFonte > 0 ? c->temporadaFonte : 1;
  if (epE < 1) epE = c->episodio > 0 ? c->episodio : 1;
  if (abrindoSessao || epT != episodioAnteriorT || epE != episodioAnteriorE) {
    previaAte = 0;
    seekr_preparar(cat_id_fonte(c), c->imdbFonte[0] ? 0 : c->tmdb, epT, epE);
  }
  // The timing correction belongs to the episode being played. This function may be
  // called repeatedly for the SAME episode while the data arrives.
  if (!abrindoSessao && (epT != episodioAnteriorT || epE != episodioAnteriorE)) {
    zerarAtrasoLegenda();
  }
  // THE SOURCES ARE THIS EPISODE'S, AND ONLY ITS — issue #101.
  //
  // The streams.c list is a single, global one, and nothing invalidated it when switching
  // episode: going down from E5 to E6 in the carousel played E5's source, and
  // the "Fontes" sheet inside the player listed E5's. The only path that
  // got it right was hold-OK on the card, which redoes the search before opening the sheet —
  // and that's why the reporter (#101) described it as the way to "confirm".
  //
  // THIS FUNCTION IS THE FUNNEL: every path that switches episode goes through it
  // (episode sheet, automatic next, detail card, CW). Discarding
  // here holds for all four at once, instead of a guard per caller.
  //
  // ONLY WHEN THE LIST IS FOR ANOTHER TARGET. The search the detail page already did for THIS
  // episode stays valid; always throwing it away would cost one extra search (and
  // seconds of loading screen) on every playback that was already right.
  // And this function is re-called per frame while the episode name hasn't
  // arrived (player_atualizar), so "always" would mean every frame.
  if (cat_id_fonte(c)[0]) {
    char alvo[64];
    snprintf(alvo, sizeof alvo, "%s:%d:%d", cat_id_fonte(c), epT, epE);
    if (!abrindoSessao && stream_n() > 0 && !stream_lista_do_alvo(alvo))
      stream_invalidar("episode changed");
  }
  // T/E becomes S/E in English, and the built sentence matches no key:
  // i18n goes in the FORMAT. See idioma.h and issue #12.
  snprintf(linhaEp, sizeof linhaEp, i18n("T%dE%d"), epT, epE);
  if (epT == c->temporada && epE == c->episodio && c->nomeEpisodio[0])
    snprintf(linhaEp, sizeof linhaEp, i18n("T%dE%d · %s"), epT, epE, c->nomeEpisodio);
  for (int i = 0; i < cat_n_episodios(idx); i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (ep && ep->temporada == epT && ep->episodio == epE) {
      snprintf(linhaEp, sizeof linhaEp, i18n("T%dE%d · %s"), epT, epE, ep->nome);
      break;
    }
  }
  if(idx!=introIdx||epT!=introT||epE!=introE){
    introIdx=idx;introT=epT;introE=epE;intro_pedir(cat_id_fonte(c),epT,epE);
    credAvisado=credFimAvisado=0;credAvisadoEm=0;
  }
}

// --- duration from the catalog's free text -----------------------------------
// The `meta` field is prose, not data: "2023 · 3 h 28 min" on a movie and
// "2022 · 3 temporadas" on a series. Instead of a positional parser (which breaks
// on the first title with a different format), I look only for the two number+unit
// pairs anywhere in the string. If NEITHER is found,
// I return 0 and the caller falls back to the default — which is the right case for series.
static float duracaoDeMeta(const char *meta) {
  if (!meta) return 0.0f;
  float h = 0.0f, m = 0.0f;
  int achou = 0;
  for (const char *p = meta; *p; p++) {
    if (*p < '0' || *p > '9') continue;
    float v = 0.0f;
    while (*p >= '0' && *p <= '9') { v = v * 10.0f + (*p - '0'); p++; }
    while (*p == ' ') p++;
    // "min" has to be tested BEFORE "m": otherwise every "min" becomes minutes by
    // accident of the prefix — which would even work here, but hid the bug of the
    // day a new unit starting with m shows up.
    if (!strncmp(p, "min", 3))    { m = v; achou = 1; p += 2; }
    else if (*p == 'h')           { h = v; achou = 1; }
    if (!*p) break;
  }
  return achou ? (h * 3600.0f + m * 60.0f) : 0.0f;
}

// Cuts the synopsis at the first sentence, without going past `maxBytes`. The cut respects
// UTF-8: the catalog's titles are in Portuguese and cutting in the middle of a "ç" or
// "ã" produces an empty rectangle in the font, not a missing accent.
static void frasePrimeira(char *dst, size_t n, const char *src, size_t maxBytes) {
  if (!src || !*src) { dst[0] = 0; return; }
  if (maxBytes > n - 4) maxBytes = n - 4;
  size_t i = 0, corte = 0;
  for (; src[i] && i < maxBytes; i++)
    if (src[i] == '.') { corte = i; break; }
  if (!corte) {
    corte = i;
    // goes back to the start of a character (continuation bytes are 10xxxxxx)
    while (corte > 0 && ((unsigned char)src[corte] & 0xC0) == 0x80) corte--;
    while (corte > 0 && src[corte - 1] == ' ') corte--;
  }
  memcpy(dst, src, corte);
  dst[corte] = 0;
  if (src[i] && src[i] != '.') strncat(dst, "\xe2\x80\xa6", n - strlen(dst) - 1);
}

// --- ASPECT MODES ------------------------------------------------------------
// The web's port to native. On the web the mode touches two things of the
// <video> element: the `object-fit` and a `transform: scale()`. Here there is no element — there is
// a hardware plane positioned by video_janela() — so the two become ONE
// thing: the plane's rectangle.
//
// The translation is literal and in this order, like the web's resolveAspectRender:
//   1. the rectangle that the mode's object-fit would produce (contain/cover/fill);
//   2. multiplied by the mode's scale (resolveAspectScale), around the
//      CENTER of the screen — which is the `transform-origin: center center` over there.
// The rectangle here is VIRTUAL: it may go off screen, and going off screen is what
// "crop" means. But it is NOT what gets sent to the plane — see
// aplicarAspecto, which converts it into source + destination.
//
// MEASURED ERROR, and worth writing down because reading the web leads into it: I
// was sending this rectangle straight to the ACB, with negative x/y and a size larger than the
// screen. The ACB accepted all four calls without complaint and the log looked nice —
//   [video] janela -144,-81  2208x1242 cheia=0   <- Zoom leve   (1.15)
//   [video] janela -326,-184 2573x1447 cheia=0   <- Zoom cinema (1.34)
//   [video] janela -528,-297 2976x1674 cheia=0   <- Zoom ultra  (1.55)
// — matching the web's resolveAspectRender down to the pixel. AND THE SCREEN WENT BLACK
// in all three. Accepting the call is not displaying: a hardware plane doesn't
// discard the excess the way the browser's compositor does with transform:
// scale(), so a rectangle outside the panel doesn't become a crop, it becomes an
// invalid rectangle and the plane goes dark. Only ORIGINAL showed an image, being the only one with
// scale 1. The lesson: `resolveAspectScale` was precisely the part of the web that does NOT
// translate, because the half that did the cropping on the web isn't even in the file.
//
// You can't check this by screenshot: during playback
// /tmp/nuvio-shot.bmp comes out BLACK where the video is, because the plane sits behind the
// GL surface and glReadPixels doesn't see it. And it was that blindness that let
// the error through — the log said success, the capture was black either way, and
// only whoever looked at the TV saw it. Checking zoom requires looking at the device.
static int    aspecto = PLR_ASP_ORIGINAL;
static Uint32 toastAte = 0;      // until when the mode notice stays up
// Notice text when it is NOT the aspect mode (empty = the mode's label).
// Today only unsupported audio uses it: one notice per source, see player_atualizar.
static char   toastTexto[160];
static int    avisouAudio;
static char   dirPrefs[512];

// Labels in Portuguese. The web's are "Fit (Original)", "Crop", "Stretch",
// "Slight/Cinema/Ultra Zoom", "Fit Height", "Fit Width" — the rest of the app speaks
// Portuguese, so translating here is what keeps the screen consistent.
static const char *ASP_ROTULO[PLR_ASP_N] = {
  "Original", "Recortar", "Esticar", "Zoom leve",
  "Zoom cinema", "Zoom ultra", "Ajustar altura", "Ajustar largura"
};

const char *player_aspecto_rotulo(int modo) {
  if (modo < 0 || modo >= PLR_ASP_N) modo = PLR_ASP_ORIGINAL;
  return ASP_ROTULO[modo];
}
int player_aspecto(void) { return aspecto; }

// Where the chosen mode is saved. IT WAS SDL_GetBasePath()+"art" directly — the
// ART folder (poster/backdrop cache), not the DATA one. On the Mac the two
// live in the same place and nobody noticed; on the real device they are
// different directories (see dados_iniciar/dados_dir), and only the DATA one is what
// main.c treats as persistent — and what ajustes_dir also receives. Saving
// subtitles/aspect in the wrong folder is the kind of bug that vanishes when reopening the app: the
// TV kills the process (there is never a clean exit), and what survives is only what was
// written to the real data directory. ISSUE #42: "Settings are not
// getting saved (player caption settings)".
//
// player_dir() is called by main.c with dados_dir() (the same value that
// ajustes_dir receives); SDL_GetBasePath()+"art" stays as a last resort
// for whoever calls player_abrir without having gone through main.c (tests).
void player_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(dirPrefs, sizeof dirPrefs, "%s", dir);
}
static const char *prefsArquivo(void) {
  static char caminho[600];
  if (!dirPrefs[0]) {
    char *base = SDL_GetBasePath();
    if (base) { snprintf(dirPrefs, sizeof dirPrefs, "%sart", base); SDL_free(base); }
    else      snprintf(dirPrefs, sizeof dirPrefs, "/tmp/art");
  }
  snprintf(caminho, sizeof caminho, "%s/player.txt", dirPrefs);
  return caminho;
}

// SUBTITLE STYLE: a preference OF THE DEVICE, like the aspect — it doesn't go in
// ajustes.txt, which mirrors the web app's layout keys. Default: Netflix
// Sans Regular, white, no background, center position and drop shadow.
static VideoLegendaEstilo legEstilo = { 100, 0, 0, 5, 2, 0, 0, 0 };
static void corLegenda(int i, int *r, int *g, int *b);
static LegSync legSincronia;
static void zerarAtrasoLegenda(void) {
  legsync_limpar(&legSincronia);
  legEstilo.atrasoMs = 0;
  video_legenda_estilo(&legEstilo);
}
// See player_leg_estilo_tocou, in player.h: what the person touched wins over what the
// ASS file asks for. Persisted along with the rest — the preference can't
// hold only until the TV is turned off.
static int legTocado = PLR_LEG_NADA;

static void prefsLer(void) {
  FILE *f = fopen(prefsArquivo(), "r");
  char chave[64]; int v;
  int temTamanho = 0, escalaWeb = 0;
  if (!f) return;
  while (fscanf(f, "%63s %d", chave, &v) == 2) {
    // A value from another version (or a hand-edited file) falls back to the default instead of
    // indexing outside the labels vector.
    if (!strcmp(chave, "aspecto") && v >= 0 && v < PLR_ASP_N) aspecto = v;
    else if (!strcmp(chave, "leg_tamanho")) {
      /* Migrates the old 0..4 file without losing the device's preference. */
      static const int antigo[5]={60,80,120,160,200};
      if(v>=0&&v<=4) { legEstilo.tamanho=antigo[v]; temTamanho=1; }
      else if(v>=50&&v<=200) { legEstilo.tamanho=(v/10)*10; temTamanho=1; }
    }
    else if (!strcmp(chave, "leg_escala_web") && v == 1) escalaWeb = 1;
    else if (!strcmp(chave, "leg_cor")     && v >= 0 && v < VIDEO_LEG_NCORES) legEstilo.cor = v;
    else if (!strcmp(chave, "leg_fundo")   && v >= 0 && v <= 4)  legEstilo.fundo = v;
    else if (!strcmp(chave, "leg_pos")     && v >= 0 && v <= 7)
      legEstilo.posicao = v == 0 ? -20 : 5 + (v - 3) * 10;
    else if (!strcmp(chave, "leg_pos_v2") && v >= -20 && v <= 50 && v % 5 == 0)
      legEstilo.posicao = v;
    else if (!strcmp(chave, "leg_borda")   && v >= 0 && v <= 2)  legEstilo.borda = v ? 2 : 0;
    else if (!strcmp(chave, "leg_opacidade") && v >= 0 && v <= 3) legEstilo.opacidade = v;
    else if (!strcmp(chave, "leg_negrito") && v >= 0 && v <= 1) legEstilo.negrito = v;
    else if (!strcmp(chave, "leg_tocado")  && v >= 0) legTocado = v;
  }
  fclose(f);
  // The old table opened at 40 px at 100%; Enhanced opens at 48 px. Keep the
  // VISUAL size of existing settings when moving to the same web scale.
  if (temTamanho && !escalaWeb) {
    int pct = ((legEstilo.tamanho * 5 + 3) / 6 + 5) / 10 * 10;
    legEstilo.tamanho = pct < 50 ? 50 : pct > 200 ? 200 : pct;
  }
}

static void prefsGravar(void) {
  FILE *f = fopen(prefsArquivo(), "w");
  if (!f) return;
  fprintf(f, "aspecto %d\n", aspecto);
  fprintf(f, "leg_tamanho %d\n", legEstilo.tamanho);
  fprintf(f, "leg_escala_web 1\n");
  fprintf(f, "leg_cor %d\n",     legEstilo.cor);
  fprintf(f, "leg_fundo %d\n",   legEstilo.fundo);
  fprintf(f, "leg_pos_v2 %d\n",  legEstilo.posicao);
  fprintf(f, "leg_borda %d\n",   legEstilo.borda);
  fprintf(f, "leg_opacidade %d\n", legEstilo.opacidade);
  fprintf(f, "leg_negrito %d\n", legEstilo.negrito);
  fprintf(f, "leg_tocado %d\n", legTocado);
  fclose(f);
  dados_marcar_sujo(0);   // IDBFS (Samsung): see the ajustes.c writer
}

// Read by the tracks sheet, which is what draws the controls.
VideoLegendaEstilo *player_leg_estilo(void) { return &legEstilo; }
void player_leg_sincronizacao_limpar(void) {
  legsync_limpar(&legSincronia);
  if (legEstilo.atrasoMs) {
    legEstilo.atrasoMs = 0;
    video_legenda_estilo(&legEstilo);
  }
}
double player_leg_tempo_arquivo(double posSeg) {
  return legsync_tempo(&legSincronia, posSeg, legEstilo.atrasoMs);
}
int player_leg_sincronizar_fala(double posSeg, double inicioFala) {
  int r = legsync_marcar(&legSincronia, posSeg, inicioFala + .3, &legEstilo.atrasoMs);
  if (r) player_leg_estilo_mudou();
  return r;
}
void player_leg_estilo_mudou(void) {
  int r, g, b;
  video_legenda_estilo(&legEstilo);
  corLegenda(legEstilo.cor, &r, &g, &b);
  assrender_definir_estilo(legEstilo.negrito, legEstilo.borda != 0,
                           (r << 16) | (g << 8) | b,
                           legEstilo.fundo, legEstilo.posicao);
  prefsGravar();
}
void player_leg_estilo_tocou(int campos) {
  if (campos == PLR_LEG_NADA) legTocado = PLR_LEG_NADA;
  else legTocado |= campos;
}
int player_leg_estilo_tocado(int campo) { return (legTocado & campo) != 0; }

// Aspect ratio of the decoded FRAME. Without videoInfo yet, 16:9 — which is the
// proportion of almost every delivered file, and the assumption that makes "Original"
// open in full screen instead of flashing a wrong strip for a second.
static float aspectoQuadro(void) {
  int w = video_largura(), h = video_altura();
  if (w > 0 && h > 0) return (float)w / (float)h;
  return NV_TELA_W / NV_TELA_H;
}

typedef struct { float x, y, w, h; } PlrRect;
static PlrRect miniDestino(void);
// VIDEO WINDOW ANIMATION between two rectangles (full screen <-> guide
// preview). In spaced steps, like the credits panel's retreat: each
// step is a message to the pipeline, so there are PLR_ENC_PASSOS of them in
// ~450 ms, and not one per frame. While animating, aplicarAspecto doesn't touch the
// plane — the end of the animation is what delivers the final destination.
static int     janAtiva;
static float   janT;
static Uint32  janEm;
static PlrRect janDe, janPara, janAgora;

static PlrRect aspectoRect(int modo) {
  const float tela = NV_TELA_W / NV_TELA_H;
  float q = aspectoQuadro();
  float bw, bh, sx = 1.0f, sy = 1.0f;
  PlrRect r;
  if (q <= 0.0f) q = tela;

  // 1) the mode's object-fit. The three cases are those of ASPECT_MODE_DEFINITIONS.
  switch (modo) {
    case PLR_ASP_ESTICAR:                       // fill
      bw = NV_TELA_W; bh = NV_TELA_H;
      break;
    case PLR_ASP_CROP:                          // cover
    case PLR_ASP_ZOOM_LEVE:
    case PLR_ASP_ZOOM_CINEMA:
    case PLR_ASP_FIT_ALTURA:
      if (q > tela) { bh = NV_TELA_H; bw = bh * q; }
      else          { bw = NV_TELA_W; bh = bw / q; }
      break;
    default:                                    // contain
      if (q > tela) { bw = NV_TELA_W; bh = bw / q; }
      else          { bh = NV_TELA_H; bw = bh * q; }
      break;
  }

  // 2) the mode's scale, copied line by line from resolveAspectScale.
  switch (modo) {
    case PLR_ASP_CROP:        sx = sy = (q > tela) ? q / tela : tela / q; break;
    case PLR_ASP_ESTICAR:     if (q > tela) sy = q / tela; else sx = tela / q; break;
    case PLR_ASP_ZOOM_LEVE:   sx = sy = PLR_ZOOM_LEVE;   break;
    case PLR_ASP_ZOOM_CINEMA: sx = sy = PLR_ZOOM_CINEMA; break;
    case PLR_ASP_ZOOM_ULTRA:  sx = sy = PLR_ZOOM_ULTRA;  break;
    case PLR_ASP_FIT_ALTURA:  if (q > tela) sx = sy = q / tela; break;
    case PLR_ASP_FIT_LARGURA: if (q < tela) sx = sy = tela / q; break;
    default: break;   // ORIGINAL: contain e nada mais
  }

  r.w = bw * sx;
  r.h = bh * sy;
  r.x = (NV_TELA_W - r.w) * 0.5f;
  r.y = (NV_TELA_H - r.h) * 0.5f;
  return r;
}

// The mode's VISIBLE rectangle: the virtual rectangle cut by the screen. It's what
// the GL hole follows and what becomes the plane's destination.
static PlrRect aspectoVisivel(int modo) {
  PlrRect r = aspectoRect(modo), d;
  d.x = r.x < 0.0f ? 0.0f : r.x;
  d.y = r.y < 0.0f ? 0.0f : r.y;
  d.w = (r.x + r.w > NV_TELA_W ? NV_TELA_W : r.x + r.w) - d.x;
  d.h = (r.y + r.h > NV_TELA_H ? NV_TELA_H : r.y + r.h) - d.y;
  if (d.w < 0.0f) d.w = 0.0f;
  if (d.h < 0.0f) d.h = 0.0f;
  return d;
}

// SHRINKING THE VIDEO FOR THE CREDITS PANEL.
//
// Owner's request, "like Netflix": when the credits start, the movie
// retreats to a corner and the cards stay OUTSIDE the image, instead of on top of
// it. Here that's not a CSS transform — the video is a hardware plane
// behind the GL surface, and retreating means sending the ACB a smaller
// destination rectangle (see the extensive note in video_janela).
//
// NOT ANIMATED PER FRAME, and that's the decision that matters: each change is a
// luna call to the pipeline, and this file already records that sending four
// seek positions in a row preceded the pipeline's death. There are few steps, spaced
// out, and the result reads as movement without turning a visual effect
// into a flood of commands on the device.
// 0.52 and 48 are not taste, they are the math of fitting. The related panel measures
// header (~40) + 18 + poster (318) + label (44) = ~420. With the video at 52%
// of 1080 and 48 of breathing room at the top, it ends at 609 and 471 remain to the
// bottom margin — the panel fits whole BELOW the image, which was the request.
// Raising to 0.62 gives back 346 of space and the cards cover the movie again.
#define PLR_ENC_ALVO      0.52f   // fraction of the screen the video occupies when retreated
#define PLR_ENC_TOPO      48.0f   // breathing room above the video when retreated
// More steps and shorter than the first version (were 6 x 70 ms), and with a
// CURVE instead of a constant step: the owner saw it and asked for more fluidity. The cost
// is still one pipeline call per step, so the fluidity comes
// mainly from the curve — starting and ending slowly hides the discrete
// nature of the movement far better than doubling the number of calls.
#define PLR_ENC_PASSOS      12
#define PLR_ENC_MS         38u    // between one step and the next

static float  encolhe = 1.0f;     // 1 = tela cheia
static float  encolheAlvo = 1.0f;
static float  encolheT;           // 0 = tela cheia, 1 = recuado
static Uint32 encolheEm;

// Symmetric acceleration and deceleration (smoothstep). Without it the steps are
// all the same size and the eye reads each one of them.
static float suaveEnc(float t) {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

// The plane's destination, with the retreat already applied. Anchored at the TOP: the panel lives
// in the footer, so the space that opens up has to be at the bottom.
static PlrRect destinoComRecuo(PlrRect d) {
  float k = encolhe;
  PlrRect o;
  if (k > 0.999f) return d;
  o.w = d.w * k;
  o.h = d.h * k;
  o.x = d.x + (d.w - o.w) * 0.5f;
  o.y = PLR_ENC_TOPO;
  if (o.y + o.h > NV_TELA_H) o.y = NV_TELA_H - o.h;
  if (o.y < 0.0f) o.y = 0.0f;
  return o;
}

// Sends the mode to the hardware plane. Called on opening, on mode change and
// when videoInfo arrives — before it the frame's aspect is a guess, and the mode
// computed from the guess would be wrong precisely on widescreen movies, which
// are the reason all this exists.
//
// HERE WAS THE ERROR that left the screen black in every zoom mode. I was sending the
// VIRTUAL rectangle straight to the plane — with negative x/y and a size larger than the
// screen — assuming the excess would go out the edge, as it does on the web. On the
// web the one that discards the excess is the browser's compositor; a hardware
// plane has no such step, and a rectangle outside the panel is not a crop, it's an
// invalid rectangle: the plane goes dark. Only ORIGINAL survived, being the only one
// with scale 1.
//
// The right math is the INVERSE: the destination never leaves the screen, and zoom becomes a
// SMALLER piece of the SOURCE. The virtual rectangle is still the web's —
// it just stops being what gets sent and becomes what is USED TO COMPUTE
// which slice of the frame falls inside the screen.
// Defined below, along with the mode cycle: whoever applies needs it before.
static int modoPrecisaRecorte(int modo);

static void aplicarAspecto(void) {
  PlrRect r, d;
  float qw, qh;
  int sx, sy, sw, sh;
  if (!comVideo) return;
  if (janAtiva) return;

  // In PiP every recalculation falls on the miniature — the new source's videoInfo on a
  // zap, for example, arrives AFTER the corner's video_janela and without this
  // guard it would re-expand the plane to full screen with the frame down there.
  if (mini) { PlrRect o = miniDestino();
              video_janela((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                           (int)(o.w + 0.5f), (int)(o.h + 0.5f));
              return; }

  // INHERITED VALUE. `aspecto` is saved per device, but a copied file —
  // or a mode that existed in a previous version — may bring a mode that this
  // TV doesn't honor. Falling back to ORIGINAL is better than stretching the image: stretching changes
  // the proportions of the people on screen and nobody asked for that.
  if (!video_recorte_fonte() && modoPrecisaRecorte(aspecto))
    aspecto = PLR_ASP_ORIGINAL;

  r = aspectoRect(aspecto);
  d = aspectoVisivel(aspecto);
  if (d.w < 1.0f || d.h < 1.0f || r.w < 1.0f || r.h < 1.0f) return;

  qw = (float)video_largura();
  qh = (float)video_altura();
  // Without the frame's dimensions we can't talk in source coordinates. Falls back
  // to the old path, which serves the no-crop case — and is the only one where it
  // works. As soon as videoInfo arrives, aplicarAspecto runs again.
  if (qw < 2.0f || qh < 2.0f) {
    PlrRect o = destinoComRecuo(d);
    video_janela((int)(o.x + 0.5f), (int)(o.y + 0.5f),
                 (int)(o.w + 0.5f), (int)(o.h + 0.5f));
    return;
  }

  // Which slice of the frame falls inside the destination: the whole frame maps to the
  // virtual rectangle `r`, so the slice is the rule of three of `d` inside `r`.
  sx = (int)((d.x - r.x) / r.w * qw + 0.5f);
  sy = (int)((d.y - r.y) / r.h * qh + 0.5f);
  sw = (int)(d.w / r.w * qw + 0.5f);
  sh = (int)(d.h / r.h * qh + 0.5f);
  // Even: the scaler works in 4:2:0 and an odd origin or size in chroma gives
  // half a pixel of color shift at the crop's edge.
  sx &= ~1; sy &= ~1; sw &= ~1; sh &= ~1;
  if (sx < 0) sx = 0;
  if (sy < 0) sy = 0;
  if (sx + sw > (int)qw) sw = (int)qw - sx;
  if (sy + sh > (int)qh) sh = (int)qh - sy;

  // The SOURCE comes from the whole `d` and the DESTINATION is the retreated one: it's the same content,
  // smaller. Computing the source from the already-retreated rectangle would squeeze the
  // image, because the retreat would change the rule of three without changing the frame.
  { PlrRect o = destinoComRecuo(d);
    video_janela_fonte(sx, sy, sw, sh,
                       (int)(o.x + 0.5f), (int)(o.y + 0.5f),
                       (int)(o.w + 0.5f), (int)(o.h + 0.5f)); }
}

void player_aspecto_definir(int modo) {
  if (modo < 0 || modo >= PLR_ASP_N) modo = PLR_ASP_ORIGINAL;
  aspecto = modo;
  prefsGravar();
  aplicarAspecto();
}

// DOES THE MODE NEED TO CROP? It depends on the mode AND the frame.
//
// "Fit Width" on a 2.39:1 movie fits the whole screen and crops nothing; in the
// same mode with a 4:3 the height overflows and becomes a crop. That's why the question is
// asked with the rectangle ALREADY computed, and not by a list of modes.
static int modoPrecisaRecorte(int modo) {
  PlrRect r = aspectoRect(modo);
  return r.x < -0.5f || r.y < -0.5f ||
         r.x + r.w > NV_TELA_W + 0.5f || r.y + r.h > NV_TELA_H + 0.5f;
}

// WHERE THE TARGET DOESN'T CROP, THE MODE DOESN'T ENTER THE CYCLE.
//
// Tizen only has fit and stretch (see the note in video.h: the three APIs were
// tested on the TV). Without this guard the button offered all eight modes, wrote the
// mode's name on the screen and the image either didn't change or stretched — the owner saw this
// as "scale worked but doesn't seem to be cropping, it seems to be
// stretching". Offering two modes that do what they say is better than eight in
// which six lie.
static int modoDisponivel(int modo) {
  if (video_recorte_fonte()) return 1;
  return !modoPrecisaRecorte(modo);
}

void player_toast(const char *texto, unsigned ms) {
  if (!texto || !*texto) return;
  snprintf(toastTexto, sizeof toastTexto, "%s", texto);
  toastAte = SDL_GetTicks() + ms;
}

void player_aspecto_ciclar(void) {
  int m = aspecto, i;
  // At most one lap: if nothing else is available, it stays where it is instead of
  // spinning forever.
  for (i = 0; i < PLR_ASP_N; i++) {
    m = (m + 1) % PLR_ASP_N;
    if (modoDisponivel(m)) break;
  }
  player_aspecto_definir(m);
  toastTexto[0] = 0;
  toastAte = SDL_GetTicks() + PLR_TOAST_MS;
}

void player_abrir(int indiceCatalogo, const char *url) {
  // The trailer uses the same video plane (LG) — release it before the player
  // loads the source, otherwise the new load steps on the trailer's mediaId.
  trailer_fechar();
  // WHICH IS THIS TITLE'S ORIGINAL LANGUAGE. The "Original" choice in Settings
  // resolves to this; without a notice it behaves like "don't switch track".
  //
  // The sheet is that of the title the detail screen opened, which is where
  // playback passes through. Whoever orders playback straight from the home without opening the detail
  // arrives here with an empty sheet — and then the right thing is indeed to switch nothing.
  ling_definir_original(extras_idioma_original());

  int ficaMini = querMini; querMini = 0;
  int n = cat_n(); if (n < 1) n = 1;
  idx = ((indiceCatalogo % n) + n) % n;
  aberto = 1; saindo = 0; pediuSair = 0; barraFoco = 0;
  // New title: a seek in progress from the previous one would send the old position to the new
  // pipeline as soon as the silence expires.
  scrubbing = 0; scrubPassos = 0; scrubTocava = 0;
  previaAte = 0; previaSeg = 0.0f;
  seekr_fechar();
  encolhe = 1.0f; encolheAlvo = 0.0f; encolheT = 0.0f; encolheEm = 0;
  posplay_fechar();   // new title, the previous one's panel no longer holds
  pgDesde = 0;
  epgIdx = -1;
  // A live channel has no per-title rating: the id "cs:channel:..." doesn't
  // exist in the parental database and the request would only waste a request.
  { const CatItem *ci = cat_item(idx);
    // The COPY is made HERE, at the only instant when the index is known to be
    // that of the requested title. See item().
    if (ci) { itemFixo = *ci; temFixo = 1; } else temFixo = 0;
    artehero_logo_sessao_iniciar(temFixo ? &itemFixo : NULL);
    canalSessao = ci && (!strcmp(ci->tipo, "channel") || !strcmp(ci->tipo, "tv"));
    if (canalSessao) itemCanal = *ci;
    // Only CH+/- done inside the PiP (player_manter_mini) keeps the miniature
    // on the switch — the old stream stays on air until the new source arrives through
    // the usual flow. Any other opening (OK in the guide, movie, series)
    // returns to full screen and stops the corner's video.
    if (ficaMini && canalSessao) { mini = 1; aberto = 0; }
    else if (mini || ficaMini) { mini = 0; miniGuia = 0; video_parar(); }
    else miniGuia = 0;
    janAtiva = 0;
    avisarCascaAberto(aberto);
    if (ci && ci->imdb[0] && !canalSessao) parental_pedir(ci->imdb);
    // The EPG grid starts downloading now: the OSD's "now/next" banner and the
    // guide overlay depend on it. Idempotent.
    if (canalSessao) { epg_iniciar(); guia_carregar(); } }
  tocando = 1; visivel = 1; anim = 0.0f; entrada = 0.0f; soBarra = 0; cheio = 1.0f;
  pedFontes = erroFonte = pedFaixas = pedProxT = pedProxE = 0; inicioImagem = 0;
  erroTitulo[0] = erroDica[0] = 0;
  pedGuia = pedZap = 0;
  retomadaAplicada=0; semRetomada=0;
  botao = botaoTransporte = PLR_PLAY;
  maisAcoes = statsVisivel = 0;
  memset(focoB, 0, sizeof focoB);
  posSeg = 0.0f; relogio_zerar(&relLeg);
  ultimoInput = SDL_GetTicks();
  esperandoFonte = (url == NULL);
  // An external subtitle belongs to the session that ended, not this one.
  faixas_reiniciar();
  // The aspect mode belongs to the DEVICE, not the session: rereading here is what makes
  // "Zoom cinema" keep holding on the next movie, as on the web.
  prefsLer();
  // The delay is only for this playback: neither another title nor another episode should
  // inherit the sync. The native pipeline keeps a copy of the style.
  zerarAtrasoLegenda();
  toastAte = 0; toastTexto[0] = 0; avisouAudio = 0;
  prebuscaUrl[0] = 0;
  comVideo = (url && *url && video_tocar(url));
  mkvass_video_aberto(comVideo);
  aplicarAspecto();

  const CatItem *c = item();
  float d = c ? duracaoDeMeta(c->meta) : 0.0f;
  duracaoSeg = d > 1.0f ? d : PLR_DUR_PADRAO;

  // The episode's identity is independent of focus on the navigation panel.
  //
  // HERE THE EPISODE IS NOT YET FINAL, and that's why this call must not
  // discard the source list (issue #101): what comes in is the item's progress
  // ("Continuar assistindo"), and whoever opened says the real episode on the
  // next line (episodioDoDetalhe / cwTocar / player_definir_episodio in
  // app.c). Without this lock, playing E6 with progress on E5 would throw away the
  // search the detail page had already done for E6 — correct in the result, and
  // a few seconds of "abrindo fonte" charged for nothing.
  //
  // Nothing is left uncovered: app.c checks the list's owner (stream_lista_do_alvo)
  // before playing and redoes the search if it's for another target.
  abrindoSessao = 1;
  player_definir_episodio(c ? c->temporada : 0, c ? c->episodio : 0);
  abrindoSessao = 0;
  if (url && *url && !comVideo) erroSemVideo();
}

int player_aberto(void)    { return aberto; }
int player_quer_sair(void) { return pediuSair; }

// --- ASS SUBTITLE PRE-FETCH BEFORE THE VIDEO (#92, v1.4.7) -------------------
//
// In the report's log (webOS 25, Torrentio -> Real-Debrid) every mkvass Range
// made while the video was playing was cut off (77465 and 11929 bytes, always)
// and the rest was refused, while the video — the same file — played. It's not
// known whether it's the CDN limiting connections to the file with the pipeline holding
// one (hypothesis, not proven), the person's network or webOS 25. What can be done
// without knowing: read what the subtitle needs BEFORE the URL goes to the pipeline. The screen
// stays on "abrindo fonte" (esperandoFonte) until the pre-fetch finishes or hits
// MKVASS_PREBUSCA_MS; then the video starts with what arrived and the thread carries on.
//
// ONLY FOR MKV WITH A SUBTITLE TO HARVEST: a full-screen VOD session, subtitle
// preference on and the source SAYING it's .mkv (url, file or description).
// MP4, HLS, channel, PiP and whoever doesn't want a subtitle wait for nothing. An MKV whose
// subtitle in the language isn't ASS costs one Range (the header) before the video.
#ifndef __EMSCRIPTEN__
static int temMkv(const char *t) {
  const char *p;
  for (p = t ? t : ""; (p = strchr(p, '.')) != NULL; p++)
    if (!strncasecmp(p, ".mkv", 4)) return 1;
  return 0;
}

// The ordinal of the subtitle that the AUTOMATIC subtitle will turn on, by the same rule
// (ling_legenda_auto, embedded first). The languages come from the file's
// header, in TrackEntry order — the same order as the TV's list.
static int escolherLegendaPrebusca(const char *const *idiomas, int n) {
  int r = ling_legenda_auto(ling_legenda(), idiomas, n, 1, NULL, 0, 1);
  return r >= 0 && r < n ? r : -1;
}

static int prebuscaCabe(const char *url) {
  const char *pref = ling_legenda();
  const Stream *s = stream_item(stream_atual());
  if (mini || ehCanal() || !url || !*url) return 0;
  if (!pref || !*pref || !strcasecmp(pref, "none")) return 0;
  if (s && strcmp(s->url, url)) s = NULL;     // torrent resolved: the url is another
  if (s && s->mp4) return 0;
  return temMkv(url) || (s && (temMkv(s->arquivo) || temMkv(s->descricao) || temMkv(s->rotulo)));
}
#endif

static void tocarFonte(const char *url) {
  comVideo = video_tocar(url);
  mkvass_video_aberto(comVideo);
  if (!comVideo) erroSemVideo();
  // In PiP the new source retouches the same corner — aplicarAspecto's full-screen
  // destination only holds with the screen open.
  if (mini) { PlrRect r = miniDestino();
              video_janela((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                           (int)(r.w + 0.5f), (int)(r.h + 0.5f)); }
  else aplicarAspecto();
}
// Only after loadCompleted. Before that the pipeline hasn't put anything on the
// hardware plane yet, and punching the surface early swapped the art for a BLACK
// rectangle while the stream opened — which was the "click play and it stays black".
void player_definir_fonte(const char *url) {
  if ((!aberto && !mini) || !url || !*url) return;
  esperandoFonte = 0;
  erroFonte = 0;
#ifndef __EMSCRIPTEN__
  prebuscaUrl[0] = 0;
  if (prebuscaCabe(url) && mkvass_prebuscar(url, escolherLegendaPrebusca, retomarPct / 100.0)) {
    // The video waits (player_atualizar releases it): the screen stays on "abrindo fonte".
    if (comVideo) { video_parar(); comVideo = 0; mkvass_video_aberto(0); }
    snprintf(prebuscaUrl, sizeof prebuscaUrl, "%s", url);
    prebuscaDesde = SDL_GetTicks();
    esperandoFonte = 1;
    return;
  }
#endif
  tocarFonte(url);
}

// Consumes the request to open the tracks sheet: whoever reads, zeroes.
int  player_pediu_faixas(void) { int v = pedFaixas; pedFaixas = 0; return v; }

int  player_com_video(void) { return comVideo && video_pronto(); }

// It's opening the stream: there is a video requested, but there is no image yet.
int  player_carregando(void) { return esperandoFonte || (comVideo && !video_pronto()); }
int  player_controles_visiveis(void) { return visivel; }
int   player_foco_na_barra(void) { return barraFoco; }
int   player_so_barra(void) { return soBarra && visivel; }
float player_posicao_seg(void) { return posSeg; }
double player_posicao_legenda_seg(void) { return posLegenda(); }

void player_encerrar(void) {
  previaAte = 0;
  seekr_fechar();
  // Save BEFORE stopping: video_parar unloads the pipeline and the position goes
  // with it. A title nearly at the end counts as fully watched — going back to a card
  // saying "2 min remaining" that actually ended is worse than rounding.
  // AN ERROR CLIP IS NOT PROGRESS. On 17/09 the Debridio scraper went down and
  // started answering 302 to https://static.debridio.com/scraperV2/500.mp4 — a
  // 26 KB mp4, 1280x720, 30 s and ZERO audio tracks. They have one clip per
  // error code (400/401/403/404/429/500), so this is not an accident of
  // a single provider: it's how the whole family signals that it failed.
  //
  // webOS loads that file without complaint — loadCompleted, playing, all
  // "No Error" — and the clip ends in 30 s. The app read that as "the episode
  // ended" and sent /scrobble/stop with 100%: THREE of the owner's episodes were
  // marked as watched on real Trakt without anyone having seen anything.
  //
  // The threshold is on duration because it's the only signal that gets here without depending on the
  // provider. Two minutes don't discard anything this catalog plays: movie and
  // series episode. A live channel already leaves through ehCanal() just below, and its
  // duration isn't even comparable.
  if (comVideo && video_pronto() && duracaoSeg > 1.0f && duracaoSeg < 120.0f &&
      !ehCanal()) {
    printf("[player] fluxo de %.0f s: curto demais para ser o titulo, "
           "progresso NAO gravado (clipe de erro do provedor?)\n", duracaoSeg);
    fflush(stdout);
  }
  if (comVideo && video_pronto() && duracaoSeg >= 120.0f && !ehCanal()) {
    // A CHANNEL doesn't record progress: a live broadcast has no "where it stopped" —
    // storing posSeg against the fallback duration would put "Globo 68%" in
    // Continuar assistindo, which is precisely what must not happen.
    // THE END IS THE SAME FOR BOTH SIDES OF THE HOUSE — issue #100.
    //
    // It was `posSeg >= duracaoSeg - 60`: only the last 60 s rounded to the
    // end, and only with the rounding does trakt.c send /scrobble/stop (it requires
    // >= 90%; below that it becomes /scrobble/pause, which marks nothing). But the
    // "next episode" card declares the episode finished 120 s before the
    // end, or at the credits marker — and on an 18 min episode that gives 88.9%.
    // Whoever accepted the next episode that the APP ITSELF offered left below
    // 90% and nothing was marked: report #100, "I have to mark it by hand".
    //
    // Now there is a single number, and it's the card's (player_regra_concluiu). The two
    // marker sources are read in the same order as ofertaProximo: the Matroska
    // chapter describes THIS copy, TheIntroDB describes the release.
    double cred = video_creditos();
    int concluiu;
    if (cred <= 1.0) cred = intro_creditos_seg();
    concluiu = player_regra_concluiu(posSeg, duracaoSeg, cred);
    float pos = concluiu ? duracaoSeg : posSeg;
    // By the CURRENT index of the title, not the stored one: after a
    // republish the stored one records progress on the wrong title.
    int ia = idxAtual();
    const CatItem *ci = item();
    home_registrar_retorno(ia, pos, duracaoSeg);
    cat_salvar_progresso_ep(ia, pos, duracaoSeg,epT,epE);
    // And also for Trakt, which is where "continue watching" comes from: recording
    // only here would leave this app disagreeing with the owner's other devices.
    if (ci && ci->imdb[0]) {
      char id[64];
      if (epT > 0 && epE > 0) snprintf(id, sizeof id, "%s:%d:%d", cat_id_fonte(ci), epT, epE);
      else snprintf(id, sizeof id, "%s", cat_id_fonte(ci));
      trakt_marcar(id, pos, duracaoSeg);
      // THE CHECK ON THE LIST, LOCALLY AND NOW — the other half of #100.
      //
      // The report is precise: "it shows the progress bar but doesn't keep
      // the check". They are two different pieces of data and the player only wrote ONE. The bar
      // comes from cat_salvar_progresso_ep, just above; the check comes from vistoep, and
      // until now NOTHING in the player touched that map — it was only filled by
      // reading /shows/<id>/progress/watched, which happens when opening the detail
      // page. That is: even with Trakt accepting the scrobble, the check only
      // appeared on the next visit.
      //
      // Optimistic on purpose, as the sheet's manual gesture already is ("the LOCAL
      // effect already happened before the thread was born", episodios.c): the next
      // Trakt read corrects it if the server refused.
      // COMPLETING IS ALSO "WATCHED" ON SIMKL AND THE ACCOUNT, and only when it completed:
      // an episode dropped at 0.8% generates `[trakt] pause ... 0.8%` (scrobble,
      // "I stopped here") and must not become history anywhere. Trakt is left
      // out of the mask because the scrobble above already closes the watched there. One
      // request per completion, and only when the local check didn't exist yet —
      // rewatching an already watched episode doesn't rewrite history.
      if (concluiu) {
        int dest = visto_destinos() & ~VISTO_TRAKT;
        if (epT > 0 && epE > 0) {
          if (vistoep_estado(cat_id_fonte(ci), epT, epE) != 1) {
            VistoPar par = { (short)epT, (short)epE };
            visto_episodios(cat_id_fonte(ci), "series", &par, 1, 1, dest);
          }
        } else if (strcmp(ci->tipo, "series")) {
          visto_titulo(ci->imdb, ci->tipo, NULL, 0, 1, dest);
        }
      }
      if (concluiu && epT > 0 && epE > 0) vistoep_definir(cat_id_fonte(ci), epT, epE, 1);
      // And for the ACCOUNT. Trakt and account are two different destinations: not every
      // user turns on Trakt, and the official app's progress comes from the account.
      sync_sujar_progresso();
    }
    // The "Continuar assistindo" row was only rebuilt in discovery's full cycle
    // (issue #38): without this the finished title stayed on it and the one that
    // just started didn't enter until the next round.
    desc_refazer_continuar();
  }
  // WHAT EACH EXIT STEP COSTS, and why this is a measurement and not a
  // fix.
  //
  // The report is "I leave the movie and it freezes", on Tizen. Two hypotheses fell before
  // becoming code: trakt_marcar already runs on its own detached thread (it doesn't
  // block anything), and local progress only touches memory and a short file.
  // What remains on the draw thread is the AVPlay teardown — p.stop() followed by
  // p.close(), synchronous, and `webapis.avplay` only exists on the main thread, so
  // there is nowhere to move it.
  //
  // If those milliseconds turn out to be thousands, the answer is not "take it off the main
  // thread" (impossible): it's the screen SAYING it is leaving instead of looking
  // frozen. Measure before choosing.
  { Uint32 t0 = SDL_GetTicks(), tv;
    if (comVideo) video_parar();
    tv = SDL_GetTicks();
    pausao_fechar();
    episodios_fechar();
    intro_desligar(); introIdx=introT=introE=-1;
    // Before legenda_desligar: the mkvass thread would still deliver a batch to the
    // overlay after the shutdown, and the next title would open with the previous
    // one's subtitle. mkvass_parar writes the partial sidecar with what has arrived.
    mkvass_parar();
    mkvass_video_aberto(0);
    prebuscaUrl[0] = 0;
    legenda_desligar();
    printf("[player] saida: video_parar %u ms, resto %u ms\n",
           (unsigned)(tv - t0), (unsigned)(SDL_GetTicks() - tv));
    fflush(stdout); }
  comVideo = 0; esperandoFonte = 0; aberto = 0; saindo = 0; pediuSair = 0;
  mini = 0; querMini = 0; miniGuia = 0; janAtiva = 0;
  avisarCascaAberto(0);
  // BOTH clocks, and not just the first frame's. `pgDesde` surviving the
  // closing would make the next playback think the notice window had already
  // run out — the notice simply wouldn't come in, with nothing in the log saying
  // why. See the note in the parental guide drawing.
  inicioImagem = 0; pgDesde = 0;
}

// MINI-PLAYER (PiP) OF A LIVE CHANNEL.
//
// Leaving a channel for the home doesn't need to kill the broadcast: the video plane
// accepts any destination rectangle (video_janela), so "leaving"
// shrinks the destination to a corner and the drawing punches the surface there — the
// decode, which was the real cost, stays exactly the same, and going back to
// full screen is instant because the stream never stopped. Only a channel enters: a
// movie in the corner has progress, episode and end to take care of; a live channel
// loses nothing.
#define PLR_PIP_W  460.0f
#define PLR_PIP_H  259.0f
#define PLR_PIP_X  (NV_TELA_W - PLR_PIP_W - 56.0f)
#define PLR_PIP_Y  (NV_TELA_H - PLR_PIP_H - 96.0f)

// The miniature destination: the box is 16:9 and the frame's aspect is respected
// INSIDE it — a 4:3 channel letterboxes in the box instead of stretching.
static PlrRect miniGuiaCaixa = { 1040.0f, 108.0f, 800.0f, 450.0f };
static PlrRect miniDestino(void) {
  PlrRect o = { PLR_PIP_X, PLR_PIP_Y, PLR_PIP_W, PLR_PIP_H };
  if (miniGuia) o = miniGuiaCaixa;
  float vw = (float)video_largura(), vh = (float)video_altura();
  if (vw > 1.0f && vh > 1.0f) {
    float ca = vw / vh, ba = o.w / o.h;
    if (ca > ba) { float h = o.w / ca; o.y += (o.h - h) * 0.5f; o.h = h; }
    else         { float w = o.h * ca; o.x += (o.w - w) * 0.5f; o.w = w; }
  }
  return o;
}

int  player_minimizavel(void) { return canalSessao && comVideo; }
int  player_mini_ativo(void)  { return mini; }
void player_manter_mini(void) { querMini = 1; }

void player_minimizar(void) {
  PlrRect r;
  if (!player_minimizavel()) { player_encerrar(); return; }
  mini = 1; pediuSair = 0; visivel = 0;
  pausao_fechar(); episodios_fechar(); posplay_fechar();
  r = miniDestino();
  video_janela((int)(r.x + 0.5f), (int)(r.y + 0.5f),
               (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}

// Full screen "contain" by the frame's aspect: the end of the grow
// animation. The real aspect mode (zoom, crop) enters on the last
// step, via aplicarAspecto.
static PlrRect telaCheia(void) {
  PlrRect o = { 0.0f, 0.0f, NV_TELA_W, NV_TELA_H };
  float q = aspectoQuadro(), t = NV_TELA_W / NV_TELA_H;
  if (q > t + 0.01f) { o.h = NV_TELA_W / q; o.y = (NV_TELA_H - o.h) * 0.5f; }
  else if (q < t - 0.01f) { o.w = NV_TELA_H * q; o.x = (NV_TELA_W - o.w) * 0.5f; }
  return o;
}
static void janelaMandar(PlrRect r) {
  video_janela((int)(r.x + 0.5f), (int)(r.y + 0.5f), (int)(r.w + 0.5f), (int)(r.h + 0.5f));
}
static void janelaAnimar(PlrRect de, PlrRect para) {
  janDe = de; janPara = para; janAgora = de; janT = 0.0f; janEm = 0; janAtiva = 1;
}
// One step per PLR_ENC_MS. Ease-out curve (1-(1-t)^3): starts fast and
// settles slowly, which is what reads as "the video came to the front".
static void janelaPasso(Uint32 agora) {
  float k, u;
  if (!janAtiva || agora < janEm) return;
  janT += 1.0f / (float)PLR_ENC_PASSOS;
  if (janT > 1.0f) janT = 1.0f;
  u = 1.0f - janT; k = 1.0f - u * u * u;
  janAgora.x = janDe.x + (janPara.x - janDe.x) * k;
  janAgora.y = janDe.y + (janPara.y - janDe.y) * k;
  janAgora.w = janDe.w + (janPara.w - janDe.w) * k;
  janAgora.h = janDe.h + (janPara.h - janDe.h) * k;
  janEm = agora + PLR_ENC_MS;
  if (janT >= 1.0f) {
    janAtiva = 0;
    if (mini) janelaMandar(miniDestino());
    else aplicarAspecto();
  } else janelaMandar(janAgora);
}

int player_janela_animando(float *x, float *y, float *w, float *h) {
  if (!janAtiva) return 0;
  if (x) *x = janAgora.x;
  if (y) *y = janAgora.y;
  if (w) *w = janAgora.w;
  if (h) *h = janAgora.h;
  return 1;
}

void player_mini_no_guia(float x, float y, float w, float h) {
  PlrRect de = miniDestino();
  int eraCanto = mini && !miniGuia;
  miniGuiaCaixa = (PlrRect){ x, y, w, h };
  miniGuia = 1;
  // A corner PiP that becomes the guide's preview slides from the corner to the preview.
  if (eraCanto && comVideo) janelaAnimar(de, miniDestino());
}
int  player_mini_no_guia_ativo(void) { return mini && miniGuia; }

void player_minimizar_para_guia(float x, float y, float w, float h) {
  PlrRect de;
  if (!player_minimizavel()) { player_encerrar(); return; }
  de = telaCheia();
  miniGuiaCaixa = (PlrRect){ x, y, w, h };
  miniGuia = 1;
  mini = 1; pediuSair = 0; visivel = 0; aberto = 0; saindo = 0;
  avisarCascaAberto(0);
  pausao_fechar(); episodios_fechar(); posplay_fechar();
  janelaAnimar(de, miniDestino());
}

void player_restaurar(void) {
  if (!mini) return;
  if (miniGuia && comVideo) {
    // From the guide's preview to full screen, growing, with the SAME stream: no
    // video_tocar, no source search.
    PlrRect de = miniDestino();
    miniGuia = 0;
    mini = 0; aberto = 1; saindo = 0; entrada = 0.0f;
    visivel = 1; soBarra = 0; ultimoInput = SDL_GetTicks();
    avisarCascaAberto(1);
    janelaAnimar(de, telaCheia());
    return;
  }
  miniGuia = 0;
  mini = 0; aberto = 1; saindo = 0; entrada = 0.0f;
  visivel = 1; soBarra = 0; ultimoInput = SDL_GetTicks();
  avisarCascaAberto(1);
  aplicarAspecto();   // gives the full-screen destination back to the plane
}

void player_fechar_mini(void) {
  if (!mini) return;
  mini = 0; miniGuia = 0; janAtiva = 0;
  // comVideo may already be 0 (zap in transit: the new source hasn't arrived) and the
  // old stream would stay on air — stopping is safe even without an active pipeline.
  video_parar();
  player_encerrar();
}

// The PiP over any screen: the hole opens the surface for the video plane,
// the ring becomes a frame and the channel label draws INSIDE the hole —
// the blend's alpha adds up there, so the strip darkens over the image without
// covering it (same property the controls' veil uses). The destination is
// resent only when it changes: each call to the plane is a message to the ACB, and the
// frame's real aspect may arrive seconds after the miniature opens.
void player_mini_desenhar(Uint32 agora) {
  static float lx = -1.0f, ly, lw, lh;
  PlrRect r; GfxRect f;
  float fr, fg, fb;
  (void)agora;
  if (!mini) { lx = -1.0f; return; }
  r = miniDestino();
  if (janAtiva) { lx = r.x; ly = r.y; lw = r.w; lh = r.h; }
  if (r.x != lx || r.y != ly || r.w != lw || r.h != lh) {
    video_janela((int)(r.x + 0.5f), (int)(r.y + 0.5f),
                 (int)(r.w + 0.5f), (int)(r.h + 0.5f));
    lx = r.x; ly = r.y; lw = r.w; lh = r.h;
  }
  // In the guide, the guide is the one drawing (hole in the preview, badge, borders).
  if (miniGuia) return;
  f = (GfxRect){ r.x, r.y, r.w, r.h };
  corFocoPlayer(&fr, &fg, &fb);
  // Hole with the SAME radius as the ring: without it the video plane is rectangular and
  // the frame's corners escape outside the rounded frame.
#if defined(__APPLE__) && defined(NV_MAC_VIDEO)
  mac_video_desenhar();
#else
  gfx_furo_raio(f, 0.14f);
#endif
  // Thickness in pixels (gfx_anel): NV_ANEL_FOCO / f.w gave 2.25 px on a
  // 16:9 frame, because the ring measures in a fraction of the HEIGHT.
  gfx_anel(f, 0.14f, NV_ANEL_FOCO, fr, fg, fb, 0.85f);
  // The label is ONE line only inside the hole: red dot + AO VIVO +
  // channel + program on air, cut at the frame's right edge so long names
  // don't spill over the ring.
  gfx_cor((GfxRect){ f.x, f.y + f.h - 50.0f, f.w, 50.0f },
          0.0f, 0.02f, 0.02f, 0.03f, 0.78f);
  { char rot[160];
    TxtLinha lv, nm;
    float lx2 = f.x + 16.0f, ly2;
    EpgProg ag;
    snprintf(rot, sizeof rot, "%s", itemCanal.titulo[0] ? itemCanal.titulo
                                                        : i18n("Canal"));
    if (epgIdx >= 0 && epg_agora(epgIdx, time(NULL), &ag)) {
      size_t u = strlen(rot);
      snprintf(rot + u, sizeof rot - u, "  \xc2\xb7  %s", ag.titulo);
    }
    lv = txt_linha(TXT_MINI, i18n("AO VIVO"), 255, 120, 120, 255);
    nm = txt_linha(TXT_CAPTION, rot, 246, 247, 252, 255);
    ly2 = f.y + f.h - 50.0f + (50.0f - nm.h) * 0.5f;
    gfx_recorte(f.x + 1.0f, f.y + f.h - 50.0f, f.w - 2.0f, 49.0f);
    gfx_cor((GfxRect){ lx2, ly2 + (nm.h - 10.0f) * 0.5f, 10.0f, 10.0f },
            0.5f, 0.96f, 0.24f, 0.24f, 1.0f);
    lx2 += 18.0f;
    txt_desenhar_alpha(lv, lx2, ly2 + (nm.h - lv.h) * 0.5f, 1.0f);
    lx2 += lv.w + 14.0f;
    txt_desenhar_alpha(nm, lx2, ly2, 0.96f);
    gfx_sem_recorte(); }
  // The key hint lives in a dark pill under the frame: loose text over the
  // home got lost in the background, and "floated" when the miniature covered another
  // screen.
  { TxtLinha l = txt_linha(TXT_MINI,
        i18n("Azul: tela cheia · Voltar: fechar"), 205, 208, 216, 255);
    gfx_cor((GfxRect){ f.x, PLR_PIP_Y + PLR_PIP_H + 10.0f,
                       l.w + 30.0f, l.h + 14.0f },
            0.14f, 0.02f, 0.02f, 0.03f, 0.72f);
    txt_desenhar_alpha(l, f.x + 15.0f,
                       PLR_PIP_Y + PLR_PIP_H + 10.0f + 7.0f, 0.9f); }
}

// The last button of the row: "Episodios" on a series, "Relacionados" on a movie
// that has something to show. On a movie with no related items it disappears, instead of
// sitting there doing nothing.
static int controlesVisiveis(int *out) {
  int n = 0;
  out[n++] = PLR_PLAY;
  if (!ehCanal()) out[n++] = PLR_RESTART;
  if (epT > 0 && player_proximo_episodio()) out[n++] = PLR_NEXT;
  if (epT > 0) out[n++] = PLR_EPISODIOS;
  out[n++] = PLR_CC;
  out[n++] = PLR_AUDIO;
  out[n++] = PLR_FONTES;
  if (maisAcoes) {
    out[n++] = PLR_ASPECTO;
    out[n++] = PLR_INFO;
  }
  out[n++] = PLR_MORE;
  return n;
}

// THE NEXT EPISODE CARD WINDOW.
//
// The credits marker comes from outside (intro.c, third-party data) and is sometimes
// simply wrong: the report was "some appeared well
// before". A marker that fires with half an hour of episode ahead is not
// credits, and obeying it blindly takes the owner out of the episode he is watching.
//
// PROPORTIONAL SANITY WITH A CAP, and not just a fraction.
//
// The first version of this guard accepted the marker with up to 20% of the episode
// ahead, and 20% of 50 min is TEN MINUTES — the report after it kept
// being "it still appears before the end", and rightly so: ten minutes before the end
// is not credits by any measure. The fraction alone fails on the long episode.
//
// Now: at most 10% of the episode, at most 5 minutes, and never less than the
// 2 minutes of the rule below (otherwise the guard would be tighter than the
// fallback and the marker would never be worth anything).
//     22 min -> 132 s     50 min -> 300 s     80 min -> 300 s
#define PLR_CRED_FRACAO 0.10
#define PLR_CRED_TETO_S 300.0
#define PLR_CRED_PISO_S 120.0

static double credJanelaDe(double durSeg) {
  double j = durSeg * PLR_CRED_FRACAO;
  if (j > PLR_CRED_TETO_S) j = PLR_CRED_TETO_S;
  if (j < PLR_CRED_PISO_S) j = PLR_CRED_PISO_S;
  return j;
}
static double credJanela(void) { return credJanelaDe(duracaoSeg); }

// THE RULE ALONE, without the player's state and without log: it's what the test can
// call. ofertaProximo() below is it plus the reading of the two marker
// sources and the two diagnostic lines.
int player_regra_proximo(double posSeg, double durSeg, double cred) {
  if (durSeg <= 1.0) return 0;
  if (cred > 1.0 && durSeg - cred <= credJanelaDe(durSeg))
    return posSeg >= cred;   // marker accepted: it rules, and only it
  return durSeg - posSeg <= PLR_CRED_PISO_S;
}

// See the long note in player.h. Here only the math: the same rule as the card, plus
// the 60 s slack that player_encerrar already applied — it covers whoever leaves
// over the end on a title with no marker and a duration too short for the 120 s
// to be worth anything.
int player_regra_concluiu(double posSeg, double durSeg, double cred) {
  if (durSeg <= 1.0) return 0;
  if (posSeg >= durSeg - 60.0) return 1;
  return player_regra_proximo(posSeg, durSeg, cred);
}

static int ofertaProximo(void) {
  const CatEp *p=player_proximo_episodio();
  if(!p||duracaoSeg<=1)return 0;
  // TWO SOURCES, IN THIS ORDER, and it's the same order as posplay.c: the Matroska
  // chapter describes THIS copy, TheIntroDB describes the release. This
  // function only looked at TheIntroDB (via intro_ativo), so an MKV episode
  // with a credits chapter had the chapter ignored here and obeyed in the
  // movie panel — two different readings of the same file.
  double cred = video_creditos();
  if (cred <= 1.0) cred = intro_creditos_seg();
  if (cred > 1.0) {
    // SANITY: see the credJanela note above. A marker with more left than the
    // window is not credits, it's wrong data — it falls to the rule below.
    double resta = duracaoSeg - cred, janela = credJanela();
    int aceito = resta <= janela;
    // ONE LINE PER MARKER, and not per frame. Both sides are recorded on
    // purpose: only the refused one appeared in the log, and so "it still appears
    // before the end" couldn't be measured — there was no way to know whether whoever
    // opened the card was the accepted marker or the 2-minute rule with a wrong
    // duration.
    if (!credAvisado || credAvisadoEm != cred) {
      credAvisado = 1; credAvisadoEm = cred;
      printf("[posplay] creditos %s: comecam em %.0fs de %.0fs (sobram %.0fs, janela %.0fs)\n",
             aceito ? "aceito" : "RECUSADO", cred, (double)duracaoSeg,
             resta, janela);
      fflush(stdout);
    }
    // THERE IS AN ACCEPTED MARKER: IT RULES, AND ONLY IT.
    //
    // This `return` is the fix for #34. Before, an accepted marker didn't prevent
    // the 2-minute rule just below from running first: in every episode
    // whose credits start LESS than 120 s from the end — which is most of them — the
    // card came up before the marker that existed precisely to hold it back.
    // The marker was read, was approved, and was good for nothing.
    //
    // It's the same guard the movie gained in 1.0.35 (posplay.c: "there is a marker and
    // it hasn't arrived yet: do NOT fall to plan B"). The series had been left
    // out.
    if (aceito) return player_regra_proximo(posSeg, duracaoSeg, cred);
  }
  // FALLBACK with nobody's data. If the duration is wrong, it's IT that opens
  // the card early — that's why the line below says where it came from.
  if (duracaoSeg - posSeg <= PLR_CRED_PISO_S) {
    if (!credFimAvisado) {
      credFimAvisado = 1;
      printf("[posplay] 2 min finais: pos %.0fs de %.0fs\n",
             (double)posSeg, (double)duracaoSeg);
      fflush(stdout);
    }
    return 1;
  }
  return 0;
}

// Every key wakes the controls, including the one that already executed some action: on the
// device there is no command that happens with the bar hidden without bringing the
// bar along — the user needs to see the effect of what they pressed.
static void acordar(void) {
  // The Home leaves hundreds of rasterized lines in the text cache. When showing
  // the controls after some time of video, release the ones that are no longer used
  // before creating the OSD's new lines in the TV's memory.
  if (!visivel) txt_podar_inativas(120);
  visivel = 1; ultimoInput = SDL_GetTicks();
}

// THE CHANNEL'S TWO LINES on the OSD: "AGORA hh:mm–hh:mm · title" and "A SEGUIR
// hh:mm · title", from the EPG grid. Without a real grid the channel shows itself as
// "AO VIVO" — the truth, instead of an invented program.
static void linhasCanal(char *l1, size_t n1, char *l2, size_t n2) {
  time_t agoraT = time(NULL);
  EpgProg ag, px;
  struct tm lt;
  if (n1) l1[0] = 0;
  if (n2) l2[0] = 0;
  // item() already returns the session's frozen channel — the index in the catalog may
  // have been remapped by a discovery republish.
  if (!itemCanal.titulo[0]) { if (n1) snprintf(l1, n1, "%s", i18n("AO VIVO")); return; }
  if (epgIdx == -1 && epg_estado() == EPG_PRONTO) {
    epgIdx = epg_match(itemCanal.titulo);
    if (epgIdx < 0) epgIdx = -2;
  }
  if (epgIdx >= 0 && epg_agora(epgIdx, agoraT, &ag)) {
    char h1[8], h2[8];
    localtime_r(&ag.ini, &lt); strftime(h1, sizeof h1, "%H:%M", &lt);
    localtime_r(&ag.fim, &lt); strftime(h2, sizeof h2, "%H:%M", &lt);
    snprintf(l1, n1, "%s  %s\xe2\x80\x93%s  \xc2\xb7  %s",
             i18n("AGORA"), h1, h2, ag.titulo);
    if (epg_proximo(epgIdx, agoraT, 0, &px)) {
      char h3[8];
      localtime_r(&px.ini, &lt); strftime(h3, sizeof h3, "%H:%M", &lt);
      snprintf(l2, n2, "%s %s  \xc2\xb7  %s", i18n("A seguir"), h3, px.titulo);
    }
  } else {
    snprintf(l1, n1, "%s", i18n("AO VIVO"));
  }
}

// The CHANNEL's bar shows the progress of the PROGRAM on air, not of the stream — a
// live stream has no end, and posSeg against the fallback duration would say "1h12 of
// 1h54" about a broadcast that doesn't end.
static float fracCanal(void) {
  time_t agoraT = time(NULL);
  EpgProg ag;
  if (epgIdx >= 0 && epg_agora(epgIdx, agoraT, &ag) && ag.fim > ag.ini)
    return anim_clamp((float)(agoraT - ag.ini) / (float)(ag.fim - ag.ini),
                      0.0f, 1.0f);
  return 0.0f;
}

static void alternarTocando(void) {
  tocando = !tocando;
  if (comVideo) video_pausar(!tocando);
}

static void ativarBotao(int id) {
  const CatEp *prox;
  if (id < PLR_CC) botaoTransporte = id;
  switch (id) {
    case PLR_PLAY: alternarTocando(); break;
    case PLR_RESTART:
      posSeg = 0.0f;
      if (comVideo) video_buscar(0.0);
      break;
    case PLR_NEXT:
      prox = player_proximo_episodio();
      if (prox) { pedProxT = prox->temporada; pedProxE = prox->episodio; }
      break;
    case PLR_EPISODIOS: episodios_abrir(idx, epT, epE); break;
    case PLR_CC: pedFaixas = 2; break;
    case PLR_AUDIO: pedFaixas = 1; break;
    case PLR_FONTES: pedFontes = 1; break;
    case PLR_ASPECTO: player_aspecto_ciclar(); break;
    case PLR_INFO: statsVisivel = !statsVisivel; break;
    case PLR_MORE:
      maisAcoes = !maisAcoes;
      botao = maisAcoes ? PLR_ASPECTO : PLR_MORE;
      break;
    default: break;
  }
  acordar();
}

// SEEK. Only counts with the controls up: blindly, an arrow would be an
// invisible jump — with the buttons, whoever presses is looking at the bar.
//
// THREE THINGS THAT WERE WRONG HERE, all reported after use:
//
// 1. Fixed 10 s step. Holding the key, getting to the end of a movie took
//    hundreds of repeats. Now the step grows with insistence.
//
// 2. The bar RETURNED by itself to where it was. The cause wasn't the jump: it's that
//    player_atualizar rewrites posSeg with video_pos() every frame, and the
//    command to the pipeline is deferred 350 ms on purpose (SEEK_REPOUSO_MS, so as
//    not to send four positions when the owner wanted one). In the gap between the one and the
//    other, the real position was still the old one and erased the one the owner had just
//    chosen. While seeking, the seek is what rules posSeg.
//
// 3. Seeking WHILE PLAYING made the loading icon and the panel flash: each
//    jump touched the pipeline with the video running. Now the video PAUSES when the
//    seek starts and plays again by itself at the end, if it was playing — and the
//    pipeline gets ONE position, at the end, instead of one per tap.
static void saltar(int dir) {
  float passo = PLR_SALTO_SEG;
  if (!scrubbing) {
    scrubbing = 1;
    scrubPassos = 0;
    scrubTocava = tocando;
    if (tocando && comVideo) { video_pausar(1); tocando = 0; }
  }
  scrubPassos++;
  if      (scrubPassos > PLR_SALTO_D3) passo = PLR_SALTO_SEG * 12.0f;
  else if (scrubPassos > PLR_SALTO_D2) passo = PLR_SALTO_SEG * 6.0f;
  else if (scrubPassos > PLR_SALTO_D1) passo = PLR_SALTO_SEG * 3.0f;
  posSeg += dir * passo;
  posSeg = anim_clamp(posSeg, 0.0f, duracaoSeg);
  scrubUltimo = SDL_GetTicks();
  previaSeg = posSeg;
  previaAte = scrubUltimo + PLR_PREVIA_MS;
}

// End of the seek: sends the chosen position and gives back the previous state.
static void terminarSalto(void) {
  if (!scrubbing) return;
  scrubbing = 0;
  previaSeg = posSeg;
  previaAte = SDL_GetTicks() + PLR_PREVIA_MS;
  if (comVideo) {
    video_buscar(posSeg);
    if (scrubTocava) { video_pausar(0); tocando = 1; }
  }
}

void player_evento(const SDL_Event *e) {
  // The post-playback panel eats the key when it's on air; it's the most recent
  // thing on the screen and the owner is looking at it. The 2 is DOWN: it
  // dismisses the panel AND asks for the time bar back, which is the gesture the
  // owner described ("if I click down it comes up and shows the player").
  { int r = posplay_evento(e);
    if (r) { if (r == 2) acordar(); return; } }
  if (!aberto || saindo || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    saindo = 1; pediuSair = 1;
    return;
  }

  // PAUSE PANEL: with it up, the key is ITS. It comes before everything that
  // remains (including the aspect key) because it's what the web does — there
  // the `if (this.pauseOverlayVisible)` branch swallows the whole event
  // (playerScreen.js:22191). A panel that covers the screen's information and doesn't
  // respond to the first press reads as a freeze.
  // PHYSICAL PLAY/PAUSE KEY (#109): toggles and puts focus on Play, in
  // any state of the controls. Before, Samsung translated Play/Pause into
  // Enter (tools/tizen-shell.html) — with the controls up and focus on
  // Subtitles, Audio or Aspect, "Pause" opened that button's sheet instead of
  // pausing. Now the shell sends the keyboard's Pause key (keyCode 19 ->
  // SDLK_PAUSE) and the C handles it as what it is. SDLK_AUDIOPLAY/STOP cover the SDL that
  // maps media keys (Mac; LG, if the firmware delivers — not verified).
  if (k == SDLK_PAUSE || k == SDLK_AUDIOPLAY) {
    alternarTocando(); botao = botaoTransporte = PLR_PLAY; barraFoco = 0; skipFoco = 0;
    acordar(); return;
  }
  if (pausao_visivel()) {
    int r = pausao_evento(e);
    if (r == PAUSAO_RETOMAR) { alternarTocando(); acordar(); return; }
    if (r == PAUSAO_CONSUMIU) { acordar(); return; }
  }

  // CONTROLS HIDDEN: any direction only wakes the interface. A direct OK
  // pauses/resumes without navigating anything — it's the device's gesture: a tap on the center
  // and the video obeys, with no steps in between.
  // THE ASPECT KEY always counts, with controls up or hidden. On the web the mode
  // is only switched by a button inside "More Actions" — two steps with
  // a cursor that doesn't exist here. On a TV the gesture has to be one tap, and the
  // notice that comes up on the switch already says which mode it entered, so the key doesn't even
  // need the interface open. 0 is the free key on the LG remote.
  if (k == SDLK_0 || k == SDLK_KP_0) { player_aspecto_ciclar(); return; }

  // LIVE CHANNEL: the guide is its remote control. DOWN and the BLUE button open
  // the guide overlay in any state — controls up or hidden — and
  // that's where "what's on / switch channel" lives. CH+/- (scancodes
  // 480/481 of LG's SDL_webOS.h) zap in the guide's order without an overlay
  // in between; on Tizen the CH+ already arrives here as "s" via the shell (tizen-shell.html).
  if (ehCanal()) {
    int sc = e->key.keysym.scancode;
    if (sc == NV_SCANCODE_CH_UP)   { pedZap = 1;  return; }
    if (sc == NV_SCANCODE_CH_DOWN) { pedZap = -1; return; }
    if (k == SDLK_DOWN || k == SDLK_s || sc == NV_SCANCODE_BLUE) {
      pedGuia = 1; return;
    }
  }

  if (!visivel) {
    // Everything that wakes from here wakes WHOLE; only the seek below goes back to asking
    // for just the bar. Without this a soBarra from an old seek, already erased, stayed
    // in force for the next DOWN.
    soBarra = 0;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // The next episode is NO LONGER handled here: posplay_evento runs before
      // everything in player_evento and already consumes OK while the card is on
      // air. Keeping this line would make OK fire the switch twice.
      { double fim;if(trechoPulavel(&fim)){
          posSeg=(float)puloDestino(fim);if(comVideo)video_buscar(posSeg);return; } }
      // OK with the controls hidden is Play/Pause: the controls come up
      // with focus ON PLAY, not where it was last time (Subtitles, Audio,
      // Aspect). Without this the next OK opened that sheet (#109).
      botao = botaoTransporte = PLR_PLAY; barraFoco = 0;
      alternarTocando(); acordar(); return;
    }
    // LEFT/RIGHT HIDDEN ARE SEEK (#121), the YouTube and Netflix gesture: the
    // controls come up with focus ON THE BAR and the first tap already
    // moves. Before they only woke, with focus on the buttons, and the next tap
    // switched button — "I press to seek and the focus goes to the buttons".
    // The row stays one DOWN away (or one OK, #109). A live channel has
    // nowhere to seek: there it still only wakes.
    if ((k == SDLK_LEFT || k == SDLK_RIGHT) && !ehCanal()) {
      acordar();
      barraFoco = 1; skipFoco = 0; soBarra = 1;
      if (anim < 0.05f) cheio = 0.0f;   // from fully erased: the rest doesn't even start to come up
      saltar(k == SDLK_RIGHT ? 1 : -1);
      return;
    }
    if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT) {
      acordar();
      if (trechoPulavel(NULL)) { skipFoco = 1; barraFoco = 1; }
      else if (k == SDLK_DOWN) barraFoco = 0;   // BAIXO revela a fileira
    }
    return;
  }

  // In the bar-only seek (#128), LEFT/RIGHT keep seeking without
  // bringing the rest; any other key brings the full controls and keeps
  // counting through the usual path (DOWN takes to the row, OK confirms/pauses).
  if (soBarra && !(barraFoco && (k == SDLK_LEFT || k == SDLK_RIGHT))) soBarra = 0;

  // OK in the middle of a seek CONFIRMS the seek, instead of toggling play/pause.
  // Whoever presses the center with the bar running wants to stop there, and toggling the
  // state would leave the movie paused at the new point — half a command executed.
  if (scrubbing && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
    terminarSalto();
    acordar();
    return;
  }

  // CONTROLS UP: the focus moves through the buttons and OK presses the focused button.
  if (skipFoco) {
    double fim;
    if (!trechoPulavel(&fim)) skipFoco = 0;          // the segment ended under the focus
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      posSeg = (float)puloDestino(fim); if (comVideo) video_buscar(posSeg);
      skipFoco = 0; acordar(); return;
    } else if (k == SDLK_DOWN) { skipFoco = 0; acordar(); return; }
    else if (k == SDLK_UP) { acordar(); return; }
    else { acordar(); return; }                         // esquerda/direita: nada ao lado
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    // On the bar OK pauses/resumes: it's what's left that's useful, since the bar has
    // no action of its own on the web.
    if (barraFoco) { alternarTocando(); acordar(); return; }
    ativarBotao(botao);
    return;
  }
  // UP goes up to the BAR, which on the web is a real focus target
  // (`.player-progress-shell.focused` fattens the track from 6 to 10px). Without
  // this there was no way to advance the movie via the bar — only the 10s jumps of the
  // buttons, which is the defect the owner reported.
  //
  // On Enhanced, UP from the bar goes to the shortcuts in the right corner. The sheet only
  // opens with OK on Subtitles or Audio, never by a second UP on the bar.
  if (k == SDLK_UP) {
    if (!barraFoco) {
      barraFoco = 1;
    } else if (trechoPulavel(NULL)) skipFoco = 1;
    else {
      barraFoco = 0;
      if (botao < PLR_CC) { botaoTransporte = botao; botao = PLR_CC; }
    }
    acordar();
    return;
  }
  if (barraFoco) {
    // On the bar, LEFT and RIGHT seek in the movie instead of switching button.
    if (k == SDLK_LEFT)       saltar(-1);
    else if (k == SDLK_RIGHT) saltar(1);
    else if (k == SDLK_DOWN) {
      barraFoco = 0;
      if (botao >= PLR_CC) botao = botaoTransporte;
    }
    acordar();
    return;
  }
  if (k == SDLK_DOWN) {
    // The shortcuts in the right corner sit ABOVE the bar on Enhanced. DOWN from
    // them goes back to the bar; only DOWN from the transport row hides the panel.
    if (botao >= PLR_CC) { barraFoco = 1; acordar(); return; }
    barraFoco = 0;
    visivel = 0;
    ultimoInput = SDL_GetTicks();
    return;
  }
  // Optional actions (next episode and More panel) leave no gaps in the D-pad.
  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    int vis[PLR_NBTNS], n = controlesVisiveis(vis), pos = 0;
    for (int i = 0; i < n; i++) if (vis[i] == botao) { pos = i; break; }
    if (k == SDLK_LEFT && pos > 0) botao = vis[pos - 1];
    if (k == SDLK_RIGHT && pos + 1 < n) botao = vis[pos + 1];
  }
  acordar();
}

void player_atualizar(float dt, Uint32 agora) {
  // AUDIO THE TV DOESN'T PLAY (uMS errorCode 200, record 1545): the video goes on
  // mute, and without this the person had no way to know it was the source and not the
  // volume. One notice per session, 6 s, in place of the aspect one.
  if (comVideo && !avisouAudio && video_audio_nao_suportado()) {
    avisouAudio = 1;
    snprintf(toastTexto, sizeof toastTexto, "%s",
             i18n("Esta TV não toca o áudio desta fonte. Troque a fonte ou o áudio."));
    toastAte = agora + 6000;
  }
  janelaPasso(agora);
  if (!aberto) {
    prebuscaUrl[0] = 0;
    return;
  }

  // PRE-FETCH: releases the video when it has finished (ready, gave up, nothing to
  // harvest) or when the cap expired — what didn't arrive comes in the background.
  // (On Samsung prebuscaUrl is never filled: the block doesn't run.)
  if (prebuscaUrl[0]) {
    int fase = mkvass_prebusca_fase();
    Uint32 esperou = agora - prebuscaDesde;
    if (fase != 1 || esperou >= (Uint32)MKVASS_PREBUSCA_MS) {
      char u[sizeof prebuscaUrl];
      long ped = 0, bytes = 0; int col = 0, tot = 0;
      mkvass_estatisticas(&ped, &bytes, &col, &tot);
      printf("[player] pre-busca da legenda: video solto apos %u ms (%s; %d/%d blocos, %ld Ranges, %ld KB)\n",
             (unsigned)esperou, fase == 1 ? "teto vencido, o resto segue em segundo plano"
             : "a pre-busca acabou", col, tot, ped, bytes / 1024);
      fflush(stdout);
      snprintf(u, sizeof u, "%s", prebuscaUrl);
      prebuscaUrl[0] = 0;
      esperandoFonte = 0;
      tocarFonte(u);
    }
  }

  entrada = anim_mola(entrada, saindo ? 0.0f : 1.0f, dt, NV_MOLA_TELA);
  // Marks the first frame WITH IMAGE. It's from here that the parental guide counts
  // its time — counting from the screen opening would make the guide burn its deadline
  // while the app was still looking for a source, and it would vanish before the movie
  // appeared.
  if (!inicioImagem && comVideo && video_pronto()) { inicioImagem = agora; acordar(); }
  if (saindo && entrada < 0.02f) { aberto = 0; saindo = 0; entrada = 0.0f; avisarCascaAberto(0); return; }

  // With a pipeline, position and duration come from IT; dt only serves the
  // animations. The summed clock still exists for when there is no video
  // (on the Mac, or if the source fails): without it the bar would stay stuck at zero and the
  // screen would lie, saying nothing is happening.
  // The rectangle depends on the FRAME's aspect, and it only exists when
  // videoInfo arrives — seconds after opening. Without this re-read the mode
  // would stay computed with the 16:9 guess forever, and on a 3840x1606 file
  // (which is the real case measured on this TV) "Original" would crop the image.
  if (comVideo) {
    static int ultLarg, ultAlt;
    int lw = video_largura(), lh = video_altura();
    if (lw != ultLarg || lh != ultAlt) { ultLarg = lw; ultAlt = lh; aplicarAspecto(); }
  }

  // VIDEO RETREAT: target by the credits panel, and the path to it in a few
  // spaced steps. `encolheEm` is the next allowed instant — without it
  // this would become one pipeline call per frame.
  encolheAlvo = (posplay_visivel() && comVideo) ? 1.0f : 0.0f;   // now it's T
  if (encolheT != encolheAlvo && agora >= encolheEm) {
    float passo = 1.0f / (float)PLR_ENC_PASSOS;
    if (encolheT < encolheAlvo) {
      encolheT += passo;
      if (encolheT > encolheAlvo) encolheT = encolheAlvo;
    } else {
      encolheT -= passo;
      if (encolheT < encolheAlvo) encolheT = encolheAlvo;
    }
    encolhe = 1.0f - (1.0f - PLR_ENC_ALVO) * suaveEnc(encolheT);
    encolheEm = agora + PLR_ENC_MS;
    aplicarAspecto();
  }

  // End of the seek by inactivity: the remote doesn't send a reliable KEYUP, so
  // it's the silence that decides the person let go.
  if (scrubbing && agora - scrubUltimo > PLR_SCRUB_FIM_MS) terminarSalto();

  if (comVideo && video_ativo()) {
    double d = video_duracao();
    // SEEKING, the position is the one the owner chose. Reading video_pos() here was
    // what made the bar jump back on every key repeat.
    if (!scrubbing) posSeg = (float)video_pos();
    // Moves the harvest window of the embedded ASS subtitle (#92). Cheap: it only
    // wakes the thread when the position moved half a second.
    mkvass_passo(posSeg);
    // Video buffer slack for the SWEEP to pause (webOS reports the end
    // of the buffer; on Tizen video_buffer_fim is 0 = unknown, no pause).
    { double bf = video_buffer_fim();
      mkvass_folga(bf > 0.5 ? bf - (double)posSeg : -1.0); }
    if (d > 1.0) {
      duracaoSeg = (float)d;
      seekr_duracao(d);
      if (!scrubbing) seekr_prefetch(posSeg);
    }
    if (!retomadaAplicada && video_pronto() && d>1.0) {
      retomadaAplicada=1;
      if (retomarSeg > 0 && retomarSeg < d - 30.0) video_buscar(retomarSeg);
      else if(retomarPct>0) video_buscar(d*retomarPct/100.0);
    }
    tocando = video_tocando();
    relogio_amostra(&relLeg, video_pos(), monoSeg(), tocando && !scrubbing);
    // Every 10 s: the pipeline's raw number and the subtitle clock's, at the
    // same instant. The difference is what the interpolation adds (0..~250).
    { static double ultRel;
      double m = monoSeg();
      if (tocando && m - ultRel >= 10.0) {
        ultRel = m;
        printf("[relogio] pipeline=%.3f legenda=%.3f (%+.0f ms; amostra de %.0f ms atras)\n",
               video_pos(), relogio_ler(&relLeg, m), (relogio_ler(&relLeg, m) - video_pos()) * 1000.0,
               (m - relLeg.ultAgora) * 1000.0);
      } }
  } else if (tocando && !esperandoFonte && !erroFonte) {
    posSeg += dt;
    // A live channel doesn't "end": the fallback clock overflowing at ~1h54 mustn't
    // drop the state to paused with the broadcast still on air.
    if (posSeg >= duracaoSeg) { posSeg = duracaoSeg; if (!ehCanal()) tocando = 0; }
  }

  // POST-PLAYBACK: the next episode or the related ones, at the end of the title.
  { const CatItem *ci = item();
    int eSerie = ci && !strcmp(ci->tipo, "series");
    // A live channel has no "end": without the guard, the fallback clock would cross
    // 90% at ~1h42 of airtime and open the related panel in the middle of the
    // programming.
    if (!ehCanal())
      posplay_atualizar(dt, agora, posSeg, duracaoSeg, eSerie, idx,
                        eSerie && ofertaProximo()); }
  // With the panel on air the controls don't disappear: they are the owner's way out.
  if (posplay_visivel()) ultimoInput = agora;

  // Paused, the controls stay. Making them disappear would leave the user facing a
  // frozen frame with no hint that it was them who paused.
  if (visivel && tocando && !player_carregando() && !episodios_aberto() &&
      !stream_folha_aberta() && !faixas_aberta() && agora - ultimoInput > PLR_ESCONDE_MS) visivel = 0;
  if (epT > 0 && !strstr(linhaEp, " · ")) player_definir_episodio(epT, epE);

  // PAUSE PANEL. The condition is the translation of canShowPauseOverlay
  // (playerScreen.js:7299): paused, with an image on screen, with no sheet
  // open on top. `!player_carregando()` covers the web's `loadingVisible` and
  // `!ofertaProximo()` covers the next episode card (:8241) — both are
  // invitations to an action, and an informational panel can't compete with them.
  //
  // `!posplay_visivel()` doesn't come from the web: there post-playback is another screen. Here
  // both are a bottom strip, post-playback draws AFTER (further down
  // in this function) and would cover the sheet. Pausing at the end of an episode is common
  // precisely because the countdown is running — without this line the panel would
  // come up invisible, behind it.
  pausao_atualizar(dt, agora,
                   // `!scrubbing`: during the seek the video is paused on
                   // the player's account, and not because the owner stopped to look. Without
                   // this condition the panel came up by itself in the middle of a long
                   // seek — the "component that appears when it's paused
                   // flashing" from the report.
                   !tocando && !scrubbing && !saindo && !erroFonte &&
                   !player_carregando() &&
                   !episodios_aberto() && !stream_folha_aberta() &&
                   !faixas_aberta() && !ofertaProximo() && !posplay_visivel(),
                   idx, linhaEp);
  // With the panel up the controls LEAVE the scene. This point has gone both
  // ways: with the controls visible the owner found it worse and asked for the
  // original behavior back, with the panel alone occupying the footer, only
  // anchored lower — where the bar would be. One place, one content.
  if (pausao_visivel()) visivel = 0;
  // The post-playback panel also takes the footer for itself. DOWN gives the
  // controls back (posplay_evento answers 2), which is the documented exit.
  if (posplay_visivel()) visivel = 0;

  anim = anim_mola(anim, visivel ? 1.0f : 0.0f, dt,
                   visivel ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  // With the controls fading out, `cheio` does NOT go back to 1: the rest must
  // not reappear in the middle of the bar's fade-out. It only goes up when
  // someone asked for the full controls while they were up.
  if (visivel || soBarra)
    cheio = anim_mola(cheio, soBarra ? 0.0f : 1.0f, dt,
                      soBarra ? NV_MOLA_DESFOCO : NV_MOLA_FOCO);
  for (int i = 0; i < PLR_NBTNS; i++) {
    float alvo = (visivel && botao == i) ? 1.0f : 0.0f;
    focoB[i] = anim_mola(focoB[i], alvo, dt,
                         alvo > focoB[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
}

// hh:mm:ss only past one hour — "0:03:12" on a short episode reads as a
// formatting error, not as a time.
static void fmtTempo(char *b, size_t n, float seg, int negativo) {
  if (seg < 0.0f) seg = 0.0f;
  int t = (int)(seg + 0.5f);
  int h = t / 3600, m = (t / 60) % 60, s = t % 60;
  const char *sinal = negativo ? "-" : "";
  if (h > 0) snprintf(b, n, "%s%d:%02d:%02d", sinal, h, m, s);
  else       snprintf(b, n, "%s%d:%02d", sinal, m, s);
}

// --- icons ------------------------------------------------------------------
// REAL FILES, from art/icones (the web app's .svg files rasterized at 128px).
// Before, each glyph was built from primitives — play from a triangle, pause
// from two rectangles, subtitles from bars, aspect from four 3px lines — and
// each one was an approximation of the original.
//
// The color still comes from here: gfx_icone draws with GFX_MARCA, which takes
// the shape from the file's ALPHA, so the same PNG serves dark on the white
// focus circle and light on the translucent circle.
//
static void iconeArquivo(float cx, float cy, float a, float lum,
                         const char *nome, float tam) {
  GfxRect r = { cx - tam * 0.5f, cy - tam * 0.5f, tam, tam };
  gfx_icone(r, nome, lum, lum, lum, a * 0.94f);
}

static void iconePlayPause(float cx, float cy, float a, int pausar, float lum) {
  iconeArquivo(cx, cy, a, lum, pausar ? "pause" : "play", 30.0f);
}

static void iconeLegendas(float cx, float cy, float a, float lum) {
  iconeArquivo(cx, cy, a, lum, "legenda", PLR_ICONE_H);
}

static void iconeAudio(float cx, float cy, float a, float lum) {
  iconeArquivo(cx, cy, a, lum, "audio", PLR_ICONE_H);
}

static void iconeAspecto(float cx, float cy, float a, float lum) {
  iconeArquivo(cx, cy, a, lum, "aspecto", PLR_ICONE_H);
}

// A circular transport button: translucent when idle, in the theme color
// when focused, and the glyph always with the right contrast against its
// background.
static void botaoCirculo(float cx, float cy, float f, float a, int sel) {
  float d = PLR_BTN_D * (1.0f + 0.03f * f);
  GfxRect r = { cx - d * 0.5f, cy - d * 0.5f, d, d };
  if (sel) superficieFocoPlayer(r, 0.5f, f, 0.96f * a);
}

static float larguraPill(const char *rotulo) {
  TxtLinha l = txt_linha(TXT_PG_RELOGIO, rotulo, 255, 255, 255, 255);
  return (float)l.w + 30.0f + 12.0f + 48.0f;
}

static void botaoPill(float x, float cy, float w, float f, float a, int sel) {
  GfxRect r = { x, cy - PLR_BTN_D * 0.5f, w, PLR_BTN_D };
  if (sel) superficieFocoPlayer(r, 0.5f, f, 0.96f * a);
  else gfx_cor(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.17f * a);
}

static void corLegenda(int i,int *r,int *g,int *b){
  static const unsigned char c[VIDEO_LEG_NCORES][3]={
    {255,255,255},{255,222,48},{64,224,112},{78,156,255},{255,80,80},{18,18,18}};
  if(i<0||i>=VIDEO_LEG_NCORES)i=0;*r=c[i][0];*g=c[i][1];*b=c[i][2];
}

// An ASS block on screen: who decides each thing.
//   size, weight, shadow, opacity, background -> ALWAYS the person (accessibility)
//   color -> the file, unless the person changed the color (PLR_LEG_COR)
//   place -> the file's \pos / \an; without them, the sheet's position
// \pos comes in the header's PlayResX/PlayResY and becomes screen pixels by
// rule of three. The ASS anchor is libass's: 1-3 bottom, 4-6 middle, 7-9 top;
// 1/4/7 left, 2/5/8 center, 3/6/9 right.
#define LEG_LINHAS_MAX 6
#define LEG_LARGURA_MAX 1492.f
typedef struct { TxtLinha cor[LEG_LINHAS_MAX], borda[LEG_LINHAS_MAX]; int n; float w, h, linhaH; } LegBloco;

static void adicionarLinhaLegenda(LegBloco *bl, TxtEstilo est, const char *linha,
                                  int r, int g, int b, TxtFamilia fam, int enf) {
  if (!*linha || bl->n >= LEG_LINHAS_MAX) return;
  bl->cor[bl->n] = txt_linha_corta_enfase(est, linha, r, g, b, 255,
                                         LEG_LARGURA_MAX, fam, enf);
  bl->borda[bl->n] = legEstilo.borda
    ? txt_linha_sombra_enfase(est, linha, LEG_LARGURA_MAX, fam, enf)
    : (TxtLinha){0};
  if (bl->cor[bl->n].w > bl->w) bl->w = bl->cor[bl->n].w;
  if (bl->cor[bl->n].h > bl->linhaH * 1.15f) bl->linhaH = bl->cor[bl->n].h;
  bl->n++;
}

// SRT and the text delivered by the native player often carry hard breaks
// for another screen width. Joining the same line of speech lets this
// overlay's real width decide where to break; a new line of speech marked by
// a dash stays on its own line. Positioned ASS keeps the author's layout.
static int novaFalaLegenda(const char *s) {
  return (s[0] == '-' && s[1] == ' ') ||
         (!strncmp(s, "\xe2\x80\x93", 3) && s[3] == ' ') ||
         (!strncmp(s, "\xe2\x80\x94", 3) && s[3] == ' ');
}

static void juntarLinhasLegenda(const char *src, char *dst, size_t capacidade) {
  size_t n = 0;
  while (*src && n + 1 < capacidade) {
    if (*src == '\n' || *src == '\r') {
      while (*src == '\n' || *src == '\r' || *src == ' ' || *src == '\t') src++;
      if (n && *src) dst[n++] = novaFalaLegenda(src) ? '\n' : ' ';
    } else if (*src == ' ' || *src == '\t') {
      if (n && dst[n-1] != ' ' && dst[n-1] != '\n') dst[n++] = ' ';
      src++;
    } else dst[n++] = *src++;
  }
  while (n && (dst[n-1] == ' ' || dst[n-1] == '\n')) n--;
  dst[n] = 0;
}

// If a line of speech doesn't fit on one line, split it near the middle. The
// previous greedy cut could leave a second line with only one or two words.
static void equilibrarLegenda(char *texto, TxtEstilo est, TxtFamilia fam, int enf,
                              int tinhaQuebras) {
  char *melhor = NULL;
  float diferenca = LEG_LARGURA_MAX;
  // Text that already had breaks keeps two lines when the speech is long;
  // for a speech written on one line, it only breaks if it exceeds the safe area.
  float limiteUma = tinhaQuebras ? 1050.f : LEG_LARGURA_MAX;
  if (strchr(texto, '\n') || txt_medir_enfase(est, texto, fam, enf) <= limiteUma)
    return;
  for (char *p = strchr(texto, ' '); p; p = strchr(p + 1, ' ')) {
    float esquerda, direita, d;
    *p = 0;
    esquerda = txt_medir_enfase(est, texto, fam, enf);
    direita = txt_medir_enfase(est, p + 1, fam, enf);
    *p = ' ';
    if (esquerda > LEG_LARGURA_MAX || direita > LEG_LARGURA_MAX) continue;
    d = esquerda > direita ? esquerda - direita : direita - esquerda;
    if (d < diferenca) { diferenca = d; melhor = p; }
  }
  if (melhor) *melhor = '\n';
}

static void montarBloco(const LegendaCue *c, TxtEstilo est, int r, int g, int b, LegBloco *bl) {
  char texto[768], *linha, *salva;
  TxtFamilia fam = TXT_FAMILIA_NETFLIX;
  int enf = ((legEstilo.negrito || c->negrito) ? TXT_ENF_NEGRITO : 0) |
            (c->italico ? TXT_ENF_ITALICO : 0);
  bl->n = 0; bl->w = 0; bl->h = 0;
  // On Enhanced webOS the sheet uses 4.4vh at 100% and line-height 1.2, no gap.
  bl->linhaH = 48.f * (50 + (est - TXT_LEG_50) * 10) / 100.f * 1.2f;
  if (c->an == 0 && c->resX == 0.f && c->resY == 0.f) {
    juntarLinhasLegenda(c->texto, texto, sizeof texto);
    equilibrarLegenda(texto, est, fam, enf, strchr(c->texto, '\n') != NULL);
  } else snprintf(texto, sizeof texto, "%s", c->texto);
  linha = strtok_r(texto, "\n", &salva);
  while (linha && bl->n < LEG_LINHAS_MAX) {
    char atual[768] = "", candidato[768];
    char *palavra, *salvaPalavra;
    palavra = strtok_r(linha, " \t", &salvaPalavra);
    while (palavra && bl->n < LEG_LINHAS_MAX) {
      snprintf(candidato, sizeof candidato, "%s%s%s", atual,
               *atual ? " " : "", palavra);
      if (*atual && txt_medir_enfase(est, candidato, fam, enf) > LEG_LARGURA_MAX) {
        adicionarLinhaLegenda(bl, est, atual, r, g, b, fam, enf);
        snprintf(atual, sizeof atual, "%s", palavra);
      } else snprintf(atual, sizeof atual, "%s", candidato);
      palavra = strtok_r(NULL, " \t", &salvaPalavra);
    }
    adicionarLinhaLegenda(bl, est, atual, r, g, b, fam, enf);
    linha = strtok_r(NULL, "\n", &salva);
  }
  bl->h = bl->n * bl->linhaH;
}

static void desenharBloco(const LegBloco *bl, float x0, float y,
                          float alphaTexto, float alphaSombra, int alinha) {
  int i;
  for (i = 0; i < bl->n; i++) {
    TxtLinha l = bl->cor[i];
    // align: 0 left (x0 is the left edge), 1 center (x0 is the center),
    // 2 right (x0 is the right edge).
    float x = alinha == 0 ? x0 : alinha == 1 ? x0 - l.w * .5f : x0 - l.w;
    float yy = y + (bl->linhaH - l.h) * .5f;
    if (legEstilo.fundo) { float fa = legEstilo.fundo * .25f * alphaSombra; gfx_cor((GfxRect){x-4,y,l.w+8,bl->linhaH},0,0,0,0,fa); }
    if (bl->borda[i].tex) {
      // The shadow has its own alpha on the web; the person's opacity affects only
      // the light glyph. The texture already contains the three blurred layers.
      txt_desenhar_alpha(bl->borda[i], x-20, yy-20, alphaSombra);
    }
    txt_desenhar_alpha(l, x, yy, alphaTexto); y += bl->linhaH;
  }
}

// CLEANS the text AVPlay delivers in onsubtitlechange (#122): SRT comes with
// <i>, <b>, <font ...> and <br>; ASS with {\\tags} and \\N. The overlay draws
// plain text, line by line. Exposed for the regression test.
void player_limpar_legenda_nativa(char *s) {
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
  // No empty lines at the ends: a trailing "\n" would become a taller block.
  while (w > s && (w[-1] == '\n' || w[-1] == ' ')) *--w = 0;
  r = s; while (*r == '\n' || *r == ' ') r++;
  if (r != s) memmove(s, r, strlen(r) + 1);
}

int player_texto_legenda_nativa(char *dst, int tam) {
  if (!video_legenda_nativa(dst, tam)) return 0;
  player_limpar_legenda_nativa(dst);
  return dst[0] != 0;
}

/* The C9's uMS limits font and scale. OpenSubtitles goes through this
 * SDL/GLES overlay, exactly like the web app's HTML overlay. Since #92 it
 * also draws ASS: several blocks at the same time, each in its own place. */
/* Where the video is IN THIS frame — that is where ASS is composited: the
 * file's signs are positioned over the image, not over the screen. It follows
 * the same path as the hardware plane: thumbnail, window animation, aspect
 * mode (including the virtual rectangle that exceeds the screen when zoomed)
 * and the credits panel inset. Without the frame dimensions, the whole
 * screen. */
static PlrRect areaVideoLegenda(void) {
  PlrRect r = { 0.0f, 0.0f, NV_TELA_W, NV_TELA_H }, d, o;
  if (video_largura() < 2 || video_altura() < 2) return r;
  if (mini) return miniDestino();
  if (janAtiva) return janAgora;
  r = aspectoRect(aspecto);
  if (encolhe > 0.999f) return r;
  d = aspectoVisivel(aspecto);
  o = destinoComRecuo(d);
  r.x = o.x + (r.x - d.x) * encolhe;
  r.y = o.y + (r.y - d.y) * encolhe;
  r.w *= encolhe; r.h *= encolhe;
  return r;
}

/* Sheet size applied to ASS: 100 % uses the app's base for dialogue; the
 * rest scales together with the special events that keep the file's style. */
static double escalaFonteAss(void) {
  int pct = legEstilo.tamanho;
  if (pct < 50) pct = 50;
  if (pct > 200) pct = 200;
  return pct / 100.0;
}

static void desenharLegendaExterna(void){
  // The embedded track only appears through the overlay when the extracted
  // window covers the scene. During reading/seek the TV still draws it, with
  // no duplicated lines.
  if (faixas_legenda_embutida_na_tv()) return;
  /* Full ASS: libass preserves the composition of signs and effects, but the
   * dialogue gets the same style as the SRT overlay. */
  int r, g, b;
  assrender_aplicar_invalidacao();
  corLegenda(legEstilo.cor, &r, &g, &b);
  assrender_definir_estilo(legEstilo.negrito, legEstilo.borda != 0,
                           (r << 16) | (g << 8) | b,
                           legEstilo.fundo, legEstilo.posicao);
  assrender_definir_cor(0, 0, 0, 0);
  if (assrender_ativo()) {
    PlrRect area = areaVideoLegenda();
    float alpha = (legEstilo.opacidade==3?.25f:legEstilo.opacidade==2?.5f:
                   legEstilo.opacidade==1?.75f:1.f) * entrada;
    assrender_definir_layout(area.x, area.y, area.w, area.h,
                             video_largura(), video_altura(), escalaFonteAss());
    assrender_desenhar(player_leg_tempo_arquivo(posLegenda()), 0, alpha,
                        0, 0, NV_TELA_W, NV_TELA_H);
    return;
  }
  LegendaCue cues[LEGENDA_SIMULTANEAS];
  int n = legenda_cues(player_leg_tempo_arquivo(posLegenda()), 0, cues, LEGENDA_SIMULTANEAS), i;
  // Without an external subtitle, the EMBEDDED one that the native player does
  // not draw (#122): the same overlay, with the person's same style sheet.
  if (n <= 0 && comVideo && player_texto_legenda_nativa(cues[0].texto, sizeof cues[0].texto)) {
    cues[0].inicio = cues[0].fim = 0; cues[0].an = 0; cues[0].negrito = cues[0].italico = 0;
    cues[0].cor = -1; cues[0].posX = cues[0].posY = -1.f; cues[0].resX = cues[0].resY = 0.f;
    cues[0].ordem = 0;
    n = 1;
  }
  if (n <= 0) return;
  int pct=legEstilo.tamanho;if(pct<50)pct=50;if(pct>200)pct=200;pct=(pct/10)*10;
  TxtEstilo est=(TxtEstilo)(TXT_LEG_50+(pct-50)/10);corLegenda(legEstilo.cor,&r,&g,&b);
  float alpha=(legEstilo.opacidade==3?.25f:legEstilo.opacidade==2?.5f:legEstilo.opacidade==1?.75f:1.f)*entrada;
  // The "normal" stack (no \pos and no \an, or \an 2): stacks from bottom to
  // top starting at the sheet's base, as SRT always did.
  float base=NV_TELA_H * .92f; // bottom: 8vh, inclusive com controles abertos
  // Same offset as Enhanced: every 5 points raises 2vh (21.6 px at 1080).
  base-=(legEstilo.posicao-5)*4.32f;
  float baseTopo = 80.f;             // \an8 stack (signs), from top to bottom
  float baseMeio = NV_TELA_H * .5f;
  for (i = 0; i < n; i++) {
    const LegendaCue *c = &cues[i];
    LegBloco bl;
    int cr = r, cg = g, cb = b;
    int an = c->an > 0 && c->an <= 9 ? c->an : 2;
    int alinha = (an - 1) % 3;        // 0 esq, 1 centro, 2 dir
    int fila   = (an - 1) / 3;        // 0 base, 1 meio, 2 topo
    if (c->cor >= 0 && !player_leg_estilo_tocado(PLR_LEG_COR)) { cr = (c->cor >> 16) & 255; cg = (c->cor >> 8) & 255; cb = c->cor & 255; }
    montarBloco(c, est, cr, cg, cb, &bl);
    if (!bl.n) continue;
    if (c->posX >= 0.f && c->posY >= 0.f && c->resX > 0.f && c->resY > 0.f) {
      // \pos: the point is the block's ANCHOR (libass): x according to align, y at
      // the bottom/middle/top of the block according to the row.
      float x = c->posX * NV_TELA_W / c->resX, y = c->posY * NV_TELA_H / c->resY;
      float yTopo = fila == 0 ? y - bl.h : fila == 1 ? y - bl.h * .5f : y;
      if (yTopo < 0) yTopo = 0; if (yTopo + bl.h > NV_TELA_H) yTopo = NV_TELA_H - bl.h;
      desenharBloco(&bl, x, yTopo, alpha, entrada, alinha);
      continue;
    }
    { float margem = 60.f;
      float x = alinha == 0 ? margem : alinha == 1 ? NV_TELA_W * .5f : NV_TELA_W - margem;
      if (fila == 2)      { desenharBloco(&bl, x, baseTopo, alpha, entrada, alinha); baseTopo += bl.h; }
      else if (fila == 1) { desenharBloco(&bl, x, baseMeio - bl.h * .5f, alpha, entrada, alinha); baseMeio += bl.h; }
      else                { base -= bl.h; desenharBloco(&bl, x, base, alpha, entrada, alinha); } }
  }
}

// POINTER (#99). The targets touch the SAME variables as the arrows (botao,
// barraFoco, skipFoco) and all of them wake the controls: moving the hand
// over the video is the "touch" that raises the bar. Clicking the video
// (outside the controls) is the OK of the hidden controls: Play/Pause.
static float barraPtrX, barraPtrW = NV_TELA_W;
static int ponteiroNoPlayer(void) {
  return ponteiro_ativo() && aberto && !saindo &&
         !posplay_visivel() && !pausao_visivel();
}
static void ponteiroAcordar(int a, int b) { (void)a; (void)b; soBarra = 0; acordar(); }
static void ponteiroPlayPause(int a, int b) {
  (void)a; (void)b;
  botao = botaoTransporte = PLR_PLAY; barraFoco = 0; skipFoco = 0;
  alternarTocando(); acordar();
}
static void ponteiroBotao(int i, int b) {
  (void)b;
  if (i < 0 || i >= PLR_NBTNS) return;
  botao = i; if (i < PLR_CC) botaoTransporte = i;
  barraFoco = 0; skipFoco = 0; acordar();
}
static void ponteiroClicarBotao(int i, int b) {
  (void)b;
  if (i < 0 || i >= PLR_NBTNS) return;
  botao = i; if (i < PLR_CC) botaoTransporte = i;
  barraFoco = 0; skipFoco = 0;
  ativarBotao(i);
}
static void ponteiroBarra(int a, int b) { (void)a; (void)b; barraFoco = 1; skipFoco = 0; acordar(); }
// Clicking the bar SEEKS there — what the mouse does in any player. A live
// channel has nowhere to go.
static void ponteiroBuscar(int a, int b) {
  float f;
  (void)a; (void)b;
  acordar();
  if (ehCanal() || duracaoSeg <= 0.0f || barraPtrW <= 0.0f) return;
  f = anim_clamp((ponteiro_x() - barraPtrX) / barraPtrW, 0.0f, 1.0f);
  posSeg = f * duracaoSeg;
  if (comVideo) video_buscar(posSeg);
}
static void ponteiroSkip(int a, int b) { (void)a; (void)b; skipFoco = 1; barraFoco = 1; acordar(); }

static void desenharAcoesEpisodio(void){
  const CatEp *prox=player_proximo_episodio();double fim;int tipo=0;
  int trecho=intro_ativo(posSeg,&fim,&tipo);
  // THE "Próximo episódio" BOX THAT USED TO BE HERE WAS DELETED. It was a
  // fixed-position rectangle at {420,720} that fell on top of the time bar,
  // with no focus and not looking clickable — the owner photographed it. The
  // next episode is now a card in the mold of the one in episodios.c, drawn by
  // posplay.c, anchored above the controls and with the same appearance
  // window this box used (ofertaProximo). Two interfaces for the same thing on
  // the same screen was the underlying defect; one is left.
  (void)prox;
  if(!trecho){skipFoco=0;return;}
  {
    // .player-skip-intro: left 64, bottom 60; with the controls up it rises
    // above them (.is-raised). The slide follows `anim`, the same spring as
    // the controls, so the button doesn't jump around.
    const char *rot=tipo==INTRO_RESUMO?i18n("Pular resumo"):
                    tipo==INTRO_CREDITOS?i18n("Pular créditos"):
                    i18n("Pular abertura");
    int sel=skipFoco&&visivel;
    int tinta = ajustes_tinta_foco();
    TxtLinha t=sel?txt_linha(TXT_BODY,rot,tinta,tinta,tinta,255):txt_linha(TXT_BODY,rot,250,250,252,255);
    // With the controls visible, anchors at 664: leaves 72 px of air up to the
    // title (which starts at ~808) and the compact 72 px button doesn't
    // invade that area.
    const float h=72.0f, lado=28.0f, ladoIcone=36.0f, intervalo=16.0f;
    float w=t.w+lado*2.0f+ladoIcone+intervalo;
    float y=(NV_TELA_H-60.0f-h)-anim*(NV_TELA_H-60.0f-h-664.0f);
    GfxRect p={64,y,w,h};
    if (ponteiroNoPlayer()) ponteiro_alvo(p.x, p.y, p.w, p.h, ponteiroSkip, NULL, 0, 0);
    if(sel) superficieFocoPlayer(p,.27f,1.0f,.96f*entrada);
    else gfx_cor(p,.27f,.118f,.118f,.118f,.85f*entrada);
    { float tintaIcone = sel ? ajustes_acento_tinta(NULL, NULL, NULL) : 1.0f;
      gfx_icone((GfxRect){64.0f+lado,y+(h-ladoIcone)*0.5f,ladoIcone,ladoIcone},
                "avancar",tintaIcone,tintaIcone,tintaIcone,entrada); }
    // The icon and the text form a single group: symmetric padding and each one
    // centered by its own box avoid the look of a loose icon in the pill.
    txt_desenhar_alpha(t,64.0f+lado+ladoIcone+intervalo,
                       y+(h-t.h)*0.5f,entrada);
  }
}

static void desenharStatsPlayer(void) {
  if (!statsVisivel) return;
  GfxRect painel = { NV_TELA_W - 478.0f, 42.0f, 430.0f, 236.0f };
  float x = painel.x + 26.0f, y = painel.y + 22.0f;
  char valor[64];
  const VideoFaixa *audio = video_audio(video_audio_atual());
  gfx_cor(painel, 0.10f, 0.04f, 0.045f, 0.06f, 0.90f * entrada);
  TxtLinha titulo = txt_linha(TXT_PG_RELOGIO, i18n("Estatísticas de reprodução"),
                              255, 255, 255, 255);
  txt_desenhar_alpha(titulo, x, y, entrada);
  y += titulo.h + 14.0f;
  const char *rotulos[4] = { i18n("Player"), i18n("Resolução"),
                             i18n("Buffer à frente"), i18n("Áudio selecionado") };
  const char *valores[4] = { i18n("webOS nativo"), valor, NULL,
                             audio ? audio->rotulo : "" };
  snprintf(valor, sizeof valor, "%d × %d", video_largura(), video_altura());
  char buffer[40];
  snprintf(buffer, sizeof buffer, "%.1f s",
           fmax(0.0, video_buffer_fim() - posSeg));
  valores[2] = buffer;
  for (int i = 0; i < 4; i++) {
    TxtLinha l = txt_linha_corta(TXT_PG_FIM, rotulos[i], 175, 178, 184, 255, 170);
    TxtLinha v = txt_linha_corta(TXT_PG_FIM, valores[i], 245, 246, 250, 255, 204);
    txt_desenhar_alpha(l, x, y, entrada);
    txt_desenhar_alpha(v, painel.x + painel.w - 26.0f - v.w, y, entrada);
    y += 33.0f;
  }
}

void player_desenhar(Uint32 agora) {
  (void)agora;
  if (!aberto) return;
  seekr_bombear();
  const CatItem *c = item();
  // LIVE COLOR: the title that PLAYS decides the color (opening, OSD, pause,
  // post-play), above everything. The key is the artwork of the opening screen
  // right below; if it doesn't have a palette yet, the detail page's is kept,
  // which is the same title. A live channel doesn't ask for it: the channel
  // logo is not a title color, and zapping would change the screen color on
  // every channel.
  if (c && c->backdrop[0] && !player_id_canal()[0]) {
    corviva_definir(artehero_url(c), CORVIVA_PLAYER);
    if (c->logo[0]) corviva_definir_logo(artehero_logo_sessao(c), CORVIVA_PLAYER);
  }

  // --- the video frame ---
  // With a pipeline there is nothing to draw: the video is on a hardware plane
  // BEHIND this surface, and what is done here is open the hole through which
  // it shows. The hole has to come from HERE and not at the end of the frame:
  // done last it would erase the controls themselves. Everything that comes
  // after (veil, bar, texts) draws over the hole and stays visible, because
  // the blend's alpha is summed — a 60% veil over the hole gives back 0.6
  // opacity, which is exactly the darkening wanted over the video.
  //
  // Without a pipeline, the frame's place gets the still key art. GFX_CARD with
  // radius 0 is the full-screen quad: the shader's crop (cover) is what keeps
  // the 16:9 art from stretching when the screen isn't exactly 16:9.
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (player_com_video() && !player_carregando()) {
#if defined(__APPLE__) && defined(NV_MAC_VIDEO)
    gfx_cor(tela, 0, 0, 0, 0, 1);
    mac_video_desenhar();
#else
    // The hole follows the SAME rectangle that went to the hardware plane, cut
    // to the screen. Always punching the whole screen, as before, left a black
    // strip in modes that don't fill everything ("Original" on a 2.39:1 delivered
    // as 2.39:1): the hole showed nothing behind the plane instead of showing
    // the plane.
    PlrRect r = destinoComRecuo(aspectoVisivel(aspecto));
    GfxRect furo;
    furo.x = r.x; furo.y = r.y; furo.w = r.w; furo.h = r.h;
    // Outside the hole it is BLACK, not the key art: it is what the TV shows next
    // to the video plane, and painting something else there would create a
    // border that doesn't exist on the device.
    // GUIDE PREVIEW GROWING: the hole follows the step's rectangle, with a
    // rounded corner, and outside it there is NO black — the guide stays in
    // view around it until the video takes the screen.
    if (janAtiva) {
      GfxRect fa = { janAgora.x, janAgora.y, janAgora.w, janAgora.h };
      gfx_furo_raio(fa, (16.0f * (1.0f - janT)) / (fa.h > 1.0f ? fa.h : 1.0f));
    } else {
      if (furo.w < NV_TELA_W - 0.5f || furo.h < NV_TELA_H - 0.5f)
        gfx_cor(tela, 0.0f, 0, 0, 0, 1.0f);
      if (furo.w > 0.0f && furo.h > 0.0f) gfx_furo(furo);
    }
#endif
  } else {
    // A CHANNEL HAS NO BACKDROP, IT HAS A LOGO. The channels addon sends the SAME
    // image in poster/background, and it is the channel's brand — a small PNG,
    // with its own background. Stretched to 1920x1080 it becomes a giant blur
    // behind the interface, which is what the owner saw and asked to remove:
    // "deixe o fundo preto ao inves do logo no background" (leave the background
    // black instead of the logo). The brand is now drawn at its own size, in
    // the center, where the name in text used to be.
    // THE SAME FULL-SCREEN POLICY as the highlight and the detail: the
    // background stored in the catalog is the card's, and here it takes 1920.
    const char *arte = (c && c->backdrop[0] && !player_id_canal()[0])
                     ? artehero_url(c) : NULL;
    GLuint tex = arte ? tex_obter_hero(arte) : 0;   // takes the whole screen
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(arte);
      gfx_rect(tela, tex, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, entrada);
      gfx_tex_aspect_atual = 0.0f;
    } else if (player_id_canal()[0]) {
      // REAL BLACK on the channel, not the interface's near-black: with the video
      // coming in behind the page, any tint here is one more layer over the
      // hardware plane.
      gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, entrada);
    } else {
      gfx_cor(tela, 0.0f, 0.04f, 0.04f, 0.05f, entrada);
    }
  }

  // Opening indicator: pulsing dots in the center, over the darkened art. A
  // spinner would require rotation in the shader; three dots in counterphase
  // say the same thing with what already exists, and read well from afar.
  if (player_carregando()) {
    GfxRect escuro = { 0, 0, NV_TELA_W, NV_TELA_H };
    int k;
    gfx_cor(escuro, 0.0f, 0, 0, 0, 0.55f * entrada);
    // THE CHANNEL BRAND COMES FROM THE BACKDROP WHEN THERE IS NO `logo`. FrostView
    // (and channel addons in general) doesn't fill `logo`: it sends the brand in
    // poster and background. Without this line it fell back to the name in text
    // — which is precisely the text the owner asked to replace with the brand.
    const char *marca = c ? artehero_logo_sessao(c) : NULL;
    if (!marca && c && player_id_canal()[0] && c->backdrop[0]) marca = c->backdrop;
    // Home/detail already normalize TMDB logos; the player was the only consumer
    // that used the raw c->logo and created a second key for the same art.
    GLuint logo = marca ? tex_obter_larg_qualquer(marca, 520) : 0;
    if (logo) {
      float ar = tex_aspecto(marca), w = 520, h = ar > 0 ? w / ar : 120;
      if (h > 160) { h = 160; w = h * ar; }
      gfx_rect((GfxRect){(NV_TELA_W-w)*.5f,NV_TELA_H*.5f-h-60,w,h},logo,
               tex_marca_escura(marca)?GFX_MARCA:GFX_TEXTO,0,0,0,0,.95f,.95f,.97f,entrada);
    } else {
      TxtLinha t = txt_linha_corta(TXT_COND_TITULO2,c?c->titulo:"Reproduzindo",240,241,244,255,680);
      txt_desenhar_alpha(t,(NV_TELA_W-t.w)*.5f,NV_TELA_H*.5f-150,entrada);
    }
    // Ring with a luminous tail, animated without new textures per frame.
    { float fr, fg, fb;
      corFocoPlayer(&fr, &fg, &fb);
      for (k = 0; k < 12; k++) {
      float ang = k * 6.2831853f / 12.0f + agora * .006f;
      float br = .18f + .82f * k / 11.0f;
      GfxRect pt = {NV_TELA_W*.5f + cosf(ang)*24 - 4,
                    NV_TELA_H*.5f + sinf(ang)*24 - 4,8,8};
      gfx_cor(pt,.5f,fr,fg,fb,br*entrada);
      }
    }
    { TxtLinha lc = txt_linha(TXT_COND_CALLOUT, "Abrindo fonte", 236, 237, 242, 255);
      txt_desenhar_alpha(lc, NV_TELA_W * 0.5f - lc.w * 0.5f,
                         NV_TELA_H * 0.5f + 50, 0.85f * entrada); }
    if (linhaEp[0]) {
      TxtLinha le = txt_linha_corta(TXT_COND_PG_FIM,linhaEp,196,198,204,255,680);
      txt_desenhar_alpha(le,(NV_TELA_W-le.w)*.5f,NV_TELA_H*.5f+94,entrada);
    }
  }
  if (erroFonte) {
    gfx_cor(tela,0,.02f,.02f,.025f,.65f);
    // Cut to the width: the reason carries the addon's name, which is the
// person's.
#if defined(__APPLE__) && !defined(NV_MAC_VIDEO)
    // The Mac is a UI testing environment: it has no TV AVPlay.
    // The generic source error was misleading when testing the Seekr thumbnail
    // here.
    const char *tituloErro="Reprodução de vídeo disponível na TV";
    const char *dicaErro="Para testar a prévia no Mac, aponte para a barra de progresso.";
#else
    const char *tituloErro=erroTitulo[0]?erroTitulo:"Não foi possível abrir a fonte";
    const char *dicaErro=erroDica[0]?erroDica:"Abra Fontes para escolher outra opção ou recarregar.";
#endif
    TxtLinha er=txt_linha_corta(TXT_CALLOUT,tituloErro,240,241,243,255,NV_TELA_W-240);
    txt_desenhar_alpha(er,(NV_TELA_W-er.w)*.5f,400,entrada);
    TxtLinha aj=txt_linha_corta(TXT_PG_FIM,dicaErro,192,194,200,255,NV_TELA_W-240);
    txt_desenhar_alpha(aj,(NV_TELA_W-aj.w)*.5f,448,entrada);
  }
  // While the source opens, only the art and the loading state are visible.
  // The OSD below may still be open from the previous source and would show a
  // bar at 0:00 and controls that make no sense before the video is ready.
  if (player_carregando()) return;

  // --- aspect mode change notice ---------------------------------------------
  // The web's #playerAspectToast, with the measures of the CSS TV block:
  //   top min(8.33vw,160px)=160  height min(6.67vw,128px)=128
  //   side padding min(3.33vw,64px)=64  font min(2.92vw,56px)=56
  //   background rgba(9,13,20,0.88), border rgba(255,255,255,0.18), radius 999 (pill)
  // It is drawn BEFORE the cut by `a`: the aspect key works with the controls
  // hidden, and a notice that only appeared with the bar up would leave the
  // change with no confirmation in the most common case.
  if (toastAte > agora) {
    // Fades out in the last 200ms, which is the TV block's `transition: opacity
    // 200ms`. Popping in and out abruptly reads as a drawing glitch.
    float resta = (float)(toastAte - agora);
    float at = (resta < 200.0f ? resta / 200.0f : 1.0f) * entrada;
    int tinta = ajustes_tinta_foco();
    float fr, fg, fb;
    corFocoPlayer(&fr, &fg, &fb);
    TxtLinha l = toastTexto[0]
        ? txt_linha_corta(TXT_PLR_TITULO, toastTexto, tinta, tinta, tinta, 242,
                          NV_TELA_W - 256.0f)
        : txt_linha(TXT_PLR_TITULO, player_aspecto_rotulo(aspecto),
                    tinta, tinta, tinta, 242);
    float pw = (float)l.w + 128.0f, ph = 128.0f;
    GfxRect pil = { (NV_TELA_W - pw) * 0.5f, 160.0f, pw, ph };
    // Radius is a FRACTION of the shorter side (see gfx.h): 0.5 is the full pill.
    gfx_cor(pil, 0.5f, fr, fg, fb, 0.88f * at);
    gfx_rect(pil, 0, GFX_BRILHO_TOPO, 0.5f, 0.20f, 0, 0.5f,
             1, 1, 1, 0.10f * at);
    txt_desenhar_alpha(l, pil.x + (pw - l.w) * 0.5f,
                       pil.y + (ph - (float)l.h) * 0.5f, at);
  }

  // BEFORE the cut by `a`: drawing it after the "clean playback" `return`
  // would make it a panel that only appears when there is already a bar on
  // screen.
  //
  // The pause overlay uses the whole screen, as in Enhanced. The base argument
  // remains only to keep the module's interface.
  pausao_desenhar(agora, NV_TELA_H - PLR_PAD_Y);

  // THE POST-PLAYBACK PANEL DRAWS HERE, and the place matters.
  //
  // It was at the END of this function, after the "clean playback" `return`
  // right below. While it didn't touch the controls, fine — there was a bar on
  // screen, `a` was high and the return didn't fire. When it started pulling
  // the controls back to take the footer alone, it started erasing itself: `a`
  // dropped to zero, the function returned before the last line and the panel
  // was never drawn. The video shrank (that lives in player_atualizar) and what
  // was left was a black screen — the two reported symptoms, the "blinks and
  // doesn't show" when opening via the button and the "shrank but everything
  // went black" in the credits, were this same return.
  //
  // BASE AT THE BOTTOM MARGIN: with the video inset, the panel takes the space
  // that opened up. Anchoring above the bar would waste the strip that the
  // inset exists to create.
  posplay_desenhar(agora, NV_TELA_H - PLR_PAD_Y);

  // PARENTAL GUIDE, top left corner (.player-parental-guide).
  //
  // MOVED TO BEFORE THE "CLEAN PLAYBACK" RETURN (issue #31, "it needs me
  // to toggle the player menu to see it"). This whole block lived after the
  // `if (a <= 0.005f) return;` below — the SAME return that had already
  // trapped the post-playback panel (see its comment, right above).
  // `a` is the OSD alpha (anim * entrada) and drops to zero as soon as the
  // controls finish disappearing, a few seconds after opening the title; the
  // guide uses its OWN clock (pgDesde/entrada/saida, no `anim`) but depended
  // on the same early `return` just for being after it in the file. Without
  // touching the menu the OSD never stays up for any time and the function
  // never reached this line; opening and closing the menu once was enough for
  // `a` to get high enough in one pass and the panel finally drew. The
  // `[pg] abriu`/`[pg] derrubado` diagnostics (below) stayed silent because
  // pgDesde is only written in here — the function never reached this line to
  // write anything.
  //
  // There used to be a rating badge here with the title's GENRE next to it,
  // which doesn't exist in the web app — genre is not a content warning, and
  // "Drama" inside an orange badge reads as a warning. The web shows up to five
  // "Category · Severity" lines from IMDb's parental guide, with a 6px vertical
  // bar in the accent color against the left.
  //
  //   .player-parental-guide  left 64, top 48
  //   .player-parental-line   6 wide, radius 3, height = the list's
  //   .player-parental-list   padding-left 20, gap 4
  //   .player-parental-item   36 high
  //   label 22/600 white 85% · separator 22/400 white 40% ·
  //   severity 22/400 white 50%
  //
  // OWN TIMING, and not the OSD's alpha. This guide is an OPENING NOTICE: it
  // says what the movie contains before the scene starts to count. Tied to the
  // OSD it reappeared every time the owner touched the control, in the middle
  // of the movie, when the information is no longer useful — "ele deveria so
  // aparecer animado no inicio do filme e depois nao deveria aparecer mais"
  // (it should only appear animated at the start of the movie and then should
  // not appear anymore).
  //
  // Counted from inicioImagem (the first frame with image, not the screen
  // opening): enters staggered line by line, stays PG_SEG_VISIVEL and leaves.
  // After that it doesn't come back in this playback.
  {
    int np = parental_n();
    // THE WINDOW STARTS WHEN THE RESPONSE ARRIVES, and not at the first frame.
    //
    // It was `tg < PG_SEG_TOTAL`, with tg counted from the first frame: seven
    // seconds. The query to api.tiffara.com has an EIGHT-second timeout. On an
    // ordinary network it arrives after the window has closed, and the badges
    // never appear — no error, nothing on screen. And it is the slow half of
    // rawldon's report (#31): "sometimes the badges appear correctly, but most of
    // the time they are missing". The other half was the request being dropped
    // when another was in flight (see parental.c).
    //
    // The PG_LIMITE_SEG ceiling keeps the original intent: this is a notice
    // from the START of the movie. If the response takes longer than that, whoever
    // is watching is already past the point where a notice makes sense, and it
    // doesn't come in anymore.
    float tg = inicioImagem ? (float)(agora - inicioImagem) / 1000.0f : -1.0f;
    // WHY IT OPENED, AND WHY IT CLOSED. Issue #31 in the second round: "I can
    // sometimes see the advisory line for only a fraction of a second, and then
    // it disappears". With only the "[parental] -> N linhas" you can't separate
    // the three causes — the guide never arrived, arrived and the window had
    // already closed, or arrived, opened and something knocked it down before
    // the seven seconds. One line per opening and one per closing, never per
    // frame.
    if (np > 0 && tg >= 0.0f && !pgDesde && tg < PG_LIMITE_SEG) {
      pgDesde = agora;
      printf("[pg] abriu: %d selos, %.1fs depois da imagem\n", np, tg);
      fflush(stdout);
    }
    if (np < 1 && pgDesde) {
      // Dropped to zero WITH THE PANEL ON SCREEN. Only parental_pedir zeroes
      // nLinhas, and it only does so when the requested imdb changes — that is,
      // someone switched titles underneath this playback.
      printf("[pg] derrubado: a guia zerou com o painel no ar (%.1fs de %.1f)\n",
             (float)(agora - pgDesde) / 1000.0f, PG_SEG_TOTAL);
      fflush(stdout);
    }
    if (np < 1) pgDesde = 0;
    if (np > 0 && pgDesde &&
        (float)(agora - pgDesde) / 1000.0f < PG_SEG_TOTAL) {
      tg = (float)(agora - pgDesde) / 1000.0f;
      float saida = anim_clamp((PG_SEG_TOTAL - tg) / PG_SEG_SAIDA, 0.0f, 1.0f);
      float lin = PG_LINHA_H, gap = PG_LINHA_GAP;
      float alt = np * lin + (np - 1) * gap;
      float y0 = PLR_PAD_Y;
      // The bar only grows after the first line has entered, otherwise it appears
      // alone pointing at nothing.
      float eB = anim_clamp((tg - 0.10f) / 0.34f, 0.0f, 1.0f);
      eB = 1.0f - (1.0f - eB) * (1.0f - eB);
      float fr, fg, fb;
      corFocoPlayer(&fr, &fg, &fb);
      { GfxRect barra = { PLR_PAD_X, y0, PG_BARRA_W, alt * eB };
        if (eB > 0.01f)
          gfx_cor(barra, 0.5f * (PG_BARRA_W / (alt * eB)),
                  fr, fg, fb, entrada * saida); }
      float xt = PLR_PAD_X + PG_BARRA_W + PG_LISTA_PADX;
      for (int i = 0; i < np; i++) {
        float yl = y0 + i * (lin + gap);
        float ts = anim_clamp((tg - 0.18f - i * 0.10f) / 0.30f, 0.0f, 1.0f);
        float ee = 1.0f - (1.0f - ts) * (1.0f - ts);   // desaceleracao
        float ag = entrada * saida * ee;
        float dx = (1.0f - ee) * 18.0f;                // entra deslizando da esquerda
        TxtLinha lr, ls, lg;
        float cy, x;
        if (ag <= 0.004f) continue;
        lr = txt_linha(TXT_PG_ROTULO, parental_rotulo(i), 255, 255, 255, 255);
        ls = txt_linha(TXT_PG_GRAV, "\xc2\xb7",
                       (int)(fr * 255.0f + 0.5f),
                       (int)(fg * 255.0f + 0.5f),
                       (int)(fb * 255.0f + 0.5f), 255);
        lg = txt_linha(TXT_PG_GRAV, parental_gravidade(i), 255, 255, 255, 255);
        cy = yl + (lin - lr.h) * 0.5f;
        x  = xt - dx;
        txt_desenhar_alpha(lr, x, cy, ag * 0.85f);  x += lr.w;
        txt_desenhar_alpha(ls, x, yl + (lin - ls.h) * 0.5f, ag * 0.40f); x += ls.w;
        txt_desenhar_alpha(lg, x, yl + (lin - lg.h) * 0.5f, ag * 0.50f);
      }
    }
  }

  float a = anim * entrada;
  // What is NOT bar or time (title, meta, buttons, clock, badges, top veil)
  // follows `ac`: disappears when seeking with only the bar (#128).
  float ac = a * cheio;
  if (ponteiroNoPlayer())
    ponteiro_alvo(0, 0, NV_TELA_W, NV_TELA_H, ponteiroAcordar, ponteiroPlayPause, 0, 0);
  desenharStatsPlayer();
  // The skip button goes ON TOP of the gradients and the controls: drawn
  // before them, the footer's 400px veil drowned it as soon as the bar came
  // up — that was the "appears and disappears" in the report. Without controls
  // it is the only thing on screen.
  if (a <= 0.005f) {
    // The chrome may be completely collapsed while the subtitle is still movie
    // content. Drawing it before the return preserves ASS/SRT/VTT during most
    // of the playback, when the bar isn't on screen.
    desenharLegendaExterna();
    desenharAcoesEpisodio(); return;
  }   // tocando limpo

  // Two gradients, as on the web: .player-controls-gradient-top (150px, 0.7 -> 0)
  // and .player-controls-gradient-bottom (200px, 0 -> 0.8). The bottom one
  // supports the title and the bar; the top one exists because the badges and
  // the rating sit at the top and without it would vanish over a bright scene.
  // Both follow the controls animation: fixed, they would leave a permanent
  // shadow on every scene.
  GfxRect veu = { 0, NV_TELA_H - PLR_GRAD_BAIXO, NV_TELA_W, PLR_GRAD_BAIXO };
  // GFX_VEU_BAIXO and not GFX_VEU: that one also darkens the LEFT (made for
  // the home hero) and left this rectangle's top left corner dark with the
  // right one transparent — the edge between the two read as a plaque.
  // When seeking with only the bar the bottom veil is lighter: it supports the
  // time without darkening the footer of the video the person is looking for.
  gfx_rect(veu, 0, GFX_VEU_BAIXO, 0, 0, 0, 0.0f, 0, 0, 0, 0.86f * a * (0.5f + 0.5f * cheio));
  { GfxRect topo = { 0, 0, NV_TELA_W, PLR_GRAD_TOPO };
    gfx_rect(topo, 0, GFX_VEU_TOPO, 0, 0, 0, 0.0f, 0, 0, 0, 0.70f * ac); }

  /*
   * Subtitle is content, while the gradient is player chrome. It needs to
   * stay above it: otherwise a yellow or red ASS gets the controls' black
   * opacity and looks olive/brown in captures with the bar open. We keep this
   * call before the controls' texts so that the subtitle stays below the
   * buttons when the user reveals them; when the chrome disappears, the
   * return above has already drawn the subtitle alone.
   */
  desenharLegendaExterna();

  // The whole block slides together: title, bar and icons are ONE object that
  // rises. Animating each line on its own produces a staggering that the
  // device doesn't have.
  // The slide follows BOTH things: the OSD appearing/disappearing (`anim`) and
  // the SCREEN opening (`entrada`). Before, only the first entered here, so
  // opening the player was a dry fade — the controls were born in their final
  // place, only transparent. With the opening also sliding, the block enters
  // from below and the screen stops "blinking" to the final state.
  //
  // The opening curve is a deceleration (1-(1-t)^3) and not the raw spring: the
  // spring overshoots and comes back, and on a 200px-tall block that bounce
  // reads as a shake.
  float eEnt  = 1.0f - (1.0f - entrada) * (1.0f - entrada) * (1.0f - entrada);
  float desce = (1.0f - anim) * PLR_DESLIZE
              + (1.0f - eEnt) * PLR_DESLIZE * 1.8f;

  // Anchoring from bottom to top, in the order of the web's .player-controls-bottom
  // column read backwards: the row of buttons sits against the bottom margin,
  // the bar is 16px above it and the meta 12px above the bar. The margin is
  // --player-controls-y (48), not the app's general margin.
  float yRowTopo = NV_TELA_H - PLR_PAD_Y - PLR_BTN_D + desce;
  float cyBotoes = yRowTopo + PLR_BTN_D * 0.5f;
  float yBarra   = yRowTopo - PLR_GAP_ROW - PLR_TIME_H
                 - PLR_TIME_GAP - PLR_TRILHO_H;

  // --- progress bar ---
  // The bar takes the whole usable width, between the player's margins. The
  // dot at the tip indicates the playback position or the focused position.
  // EDGE TO EDGE: it touches both screen edges. With a margin it read as a
  // loose component in the middle of the footer; touching, it is the edge of
  // the video.
  float bx = PLR_MARGEM, bw = NV_TELA_W - PLR_MARGEM * 2.0f;
  // SAFETY MARGIN for the CONTENT (title, meta, buttons, clock).
  //
  // The track stays edge to edge on purpose — touching, it reads as the
  // video's edge. What can't touch is the TEXT: at x=0 it falls in the zone
  // the TV cuts off due to overscan, and the owner saw the title and the time
  // cut off on both edges. They are two different roles that were sharing
  // the same x only because they were born together.
  //
  // 96 is the same side margin as the title page (NV_DETP_X, the web's
  // --tv-safe-gutter-width), so the player stops being the only place in the
  // app with its own edge rule. It stays as a local constant because
  // player.c doesn't include detail.h — and shouldn't just for a number.
  float cx = bx;
  float cw = bw;
  float frac = ehCanal()
             ? fracCanal()
             : (duracaoSeg > 0.0f ? anim_clamp(posSeg / duracaoSeg, 0.0f, 1.0f) : 0.0f);
  // With focus the track gets fatter from 6 to 10 and lighter from 0.30 to
  // 0.45, and it grows DOWNWARD from the same baseline — going up would also
  // move the meta and the title, which are anchored to it.
  // The track grows DOWNWARD from the same baseline — going up would also
  // move the title, which is anchored to it.
  float hTrilho = barraFoco ? PLR_TRILHO_H_FOCO : PLR_TRILHO_H;
  GfxRect trilho = { bx, yBarra, bw, hTrilho };
  float fr, fg, fb;
  corFocoPlayer(&fr, &fg, &fb);
  gfx_cor(trilho, PLR_TRILHO_R, 1, 1, 1, (barraFoco ? 0.45f : 0.30f) * a);
  // The bar's clickable area is taller than the 4-8 px track: a thread that
  // size can't be hit with a hand in the air.
  barraPtrX = bx; barraPtrW = bw;
  if (ponteiroNoPlayer() && a > 0.3f)
    ponteiro_alvo(bx, yBarra - 14.0f, bw, hTrilho + 28.0f, ponteiroBarra, ponteiroBuscar, 0, 0);
  int sobreBarra = ponteiroNoPlayer() && ponteiro_y() >= yBarra - 14.0f &&
                   ponteiro_y() <= yBarra + hTrilho + 14.0f &&
                   ponteiro_x() >= bx && ponteiro_x() <= bx+bw;
  float marcadorFrac = sobreBarra && !ehCanal()
                      ? anim_clamp((ponteiro_x()-bx)/bw,0,1) : frac;
  GfxRect andado = { bx, yBarra, bw * marcadorFrac, hTrilho };
  // The pipeline buffer, between what has been played and the end: it shows
  // that the video is ahead of the clock. Without pipeline data the segment
  // doesn't exist — inventing "almost fully loaded" would be worse than the
  // plain bar. On the web it is the SAME color as the fill at 0.35
  // (.player-progress-buffered).
  { float bufFrac = (!ehCanal() && duracaoSeg > 0.0f) ? anim_clamp(video_buffer_fim() / duracaoSeg, 0.0f, 1.0f) : 0.0f;
    if (bufFrac > marcadorFrac + 0.004f) {
      GfxRect buf = { bx + bw * marcadorFrac, yBarra, bw * (bufFrac - marcadorFrac), hTrilho };
      gfx_cor(buf, PLR_TRILHO_R, PLR_FILL_C, PLR_FILL_C, PLR_FILL_C, 0.35f * a);
    } }
  // Half a pixel already counts: with the test at 1.0 the start of the movie
  // drew nothing, and the bar seemed to only start moving after a while.
  if (andado.w > 0.5f)
    gfx_cor(andado, PLR_TRILHO_R, fr, fg, fb, a);
  // Light disc and accent core: the marker needs to remain distinct from the
  // bar's fill on the TV, even when both use the same live color.
  {
    float mx=bx+bw*marcadorFrac, my=yBarra+hTrilho*.5f;
    float d=(barraFoco || scrubbing || sobreBarra) ? 36.0f : 28.0f;
    const float borda=3.0f;
    gfx_cor((GfxRect){mx-d*.5f-borda,my-d*.5f-borda,d+2*borda,d+2*borda},
            .5f,0,0,0,.82f*a);
    gfx_cor((GfxRect){mx-d*.5f,my-d*.5f,d,d},
            .5f,.98f,.98f,.98f,a);
    gfx_cor((GfxRect){mx-5.0f,my-5.0f,10.0f,10.0f},
            .5f,fr,fg,fb,a);
  }

  // Movie: name only. Series: name followed by S/E and the episode title.
  // The file and the provider belong to the sources sheet, not the transport.
  float yMetaBase = yBarra - PLR_GAP_BARRA;
  if (ehCanal()) {
    // Channel: in place of the "S/E · episode" goes the schedule — what is on
    // air and what comes next, which is the part of the guide that matters
    // while it plays. The same information the overlay opens with DOWN.
    char l1[300], l2[300];
    linhasCanal(l1, sizeof l1, l2, sizeof l2);
    { TxtLinha le = txt_linha_corta(TXT_PLR_CORPO, l1, 218,220,224,255, cw*.67f);
      yMetaBase -= le.h;
      txt_desenhar_alpha(le, cx, yMetaBase, ac);
      yMetaBase -= 6; }
    if (l2[0]) {
      TxtLinha l2t = txt_linha_corta(TXT_PG_FIM, l2, 160,162,170,255, cw*.67f);
      yMetaBase -= l2t.h;
      txt_desenhar_alpha(l2t, cx, yMetaBase, ac);
      yMetaBase -= 6;
    }
  } else if (linhaEp[0]) {
    TxtLinha le=txt_linha_corta(TXT_PLR_CORPO,linhaEp,218,220,224,255,cw*.67f);
    yMetaBase-=le.h;
    txt_desenhar_alpha(le,cx,yMetaBase,ac);
    yMetaBase-=6;
  }

  // On Enhanced webOS the logo takes the title's place when it exists; the
  // name in text is the fallback during loading or for movies with no key art.
  { const char *marca = c ? artehero_logo_sessao(c) : NULL;
    GLuint logo = marca ? tex_obter_larg_qualquer(marca, 480) : 0;
    if (logo) {
      float ar = tex_aspecto(marca), w = 480.0f, h = ar > 0.0f ? w / ar : 96.0f;
      if (h > 96.0f) { h = 96.0f; w = h * ar; }
      gfx_rect((GfxRect){cx, yMetaBase - h, w, h}, logo,
               tex_marca_escura(marca) ? GFX_MARCA : GFX_TEXTO,
               0, 0, 0, 0, .95f, .95f, .97f, ac);
    } else {
      const char *nome = canalSessao ? (itemCanal.titulo[0] ? itemCanal.titulo : "Canal")
                                     : (c && c->titulo[0]) ? c->titulo : "Reproduzindo";
      TxtLinha lt = txt_linha_corta(TXT_PLR_TITULO, nome, 255, 255, 255, 255,
                                    cw - 520.0f);
      txt_desenhar_alpha(lt, cx, yMetaBase - (float)lt.h, ac);
    } }

  // Enhanced webOS splits the transport into pills in the footer and discreet
  // icons above, aligned to the right of the title.
  {
    int vis[PLR_NBTNS], n = controlesVisiveis(vis), inicioRapido = n;
    float px = cx, qx, qy = yMetaBase - 50.0f;
    for (int j = 0; j < n; j++) if (vis[j] == PLR_CC) { inicioRapido = j; break; }
    for (int j = 0; j < inicioRapido; j++) {
      int id = vis[j], sel = botao == id && !barraFoco;
      const char *rot = id == PLR_PLAY ? (tocando ? i18n("Pausar") : i18n("Reproduzir"))
                       : id == PLR_RESTART ? i18n("Reiniciar")
                       : id == PLR_EPISODIOS ? i18n("Episódios") : NULL;
      float w = rot ? larguraPill(rot) : PLR_BTN_D;
      float mid = px + (rot ? 39.0f : w * 0.5f);
      float lum = sel ? ajustes_acento_tinta(NULL, NULL, NULL) : 1.0f;
      botaoPill(px, cyBotoes, w, focoB[id], ac, sel);
      if (ponteiroNoPlayer() && ac > 0.3f)
        ponteiro_alvo(px, cyBotoes - PLR_BTN_D * 0.5f, w, PLR_BTN_D,
                      ponteiroBotao, ponteiroClicarBotao, id, 0);
      if (id == PLR_PLAY) iconePlayPause(mid, cyBotoes, ac, tocando, lum);
      else if (id == PLR_RESTART)
        iconeArquivo(mid, cyBotoes, ac, lum, "aj_rotate-ccw-clock", 30.0f);
      else if (id == PLR_NEXT)
        iconeArquivo(mid, cyBotoes, ac, lum, "avancar", 30.0f);
      else iconeArquivo(mid, cyBotoes, ac, lum, "episodios", 30.0f);
      if (rot) {
        int tinta = sel ? (int)(lum * 255.0f) : 255;
        TxtLinha l = txt_linha(TXT_PG_RELOGIO, rot, tinta, tinta, tinta, 255);
        txt_desenhar_alpha(l, px + 66.0f, cyBotoes - (float)l.h * 0.5f, ac);
      }
      px += w + PLR_BTN_GAP;
    }
    qx = cx + cw - (n - inicioRapido) * PLR_BTN_D
       - (n - inicioRapido - 1) * PLR_BTN_GAP;
    for (int j = inicioRapido; j < n; j++) {
      int id = vis[j], sel = botao == id && !barraFoco;
      float mid = qx + PLR_BTN_D * 0.5f;
      float lum = sel ? ajustes_acento_tinta(NULL, NULL, NULL) : 1.0f;
      botaoCirculo(mid, qy, focoB[id], ac, sel);
      if (ponteiroNoPlayer() && ac > 0.3f)
        ponteiro_alvo(qx, qy - PLR_BTN_D * 0.5f, PLR_BTN_D, PLR_BTN_D,
                      ponteiroBotao, ponteiroClicarBotao, id, 0);
      switch (id) {
        case PLR_CC: iconeLegendas(mid, qy, ac, lum); break;
        case PLR_AUDIO: iconeAudio(mid, qy, ac, lum); break;
        case PLR_FONTES: iconeArquivo(mid, qy, ac, lum, "fontes", PLR_ICONE_H); break;
        case PLR_ASPECTO: iconeAspecto(mid, qy, ac, lum); break;
        case PLR_INFO: iconeArquivo(mid, qy, ac, lum, "aj_info", PLR_ICONE_H); break;
        case PLR_MORE: {
          int tinta = sel ? (int)(lum * 255.0f) : 255;
          TxtLinha l = txt_linha(TXT_PLR_CORPO, maisAcoes ? "‹" : "›",
                                 tinta, tinta, tinta, 255);
          txt_desenhar_alpha(l, mid - l.w * 0.5f, qy - l.h * 0.5f, ac);
          break;
        }
        default: break;
      }
      qx += PLR_BTN_D + PLR_BTN_GAP;
    }
  }

  // The two times sit below the bar on webOS; the rest has a negative sign.
  // Live only shows the state, because there is no file duration.
  {
    char dec[24], rest[24];
    if (ehCanal()) {
      snprintf(dec, sizeof dec, "%s", i18n("AO VIVO"));
      rest[0] = 0;
    } else {
      fmtTempo(dec, sizeof dec, posSeg, 0);
      fmtTempo(rest, sizeof rest, duracaoSeg - posSeg, 1);
    }
    float ty = yBarra + hTrilho + PLR_TIME_GAP;
    TxtLinha esq = txt_linha(TXT_PG_RELOGIO, dec, 230, 235, 241, 255);
    txt_desenhar_alpha(esq, cx, ty, a);
    if (rest[0]) {
      TxtLinha dir = txt_linha(TXT_PG_RELOGIO, rest, 230, 235, 241, 255);
      txt_desenhar_alpha(dir, cx + cw - dir.w, ty, a);
    }
  }

  // The image follows the drag and stays for a moment after the last touch or
  // after the pointer leaves the track.
  if ((scrubbing || sobreBarra || (Sint32)(previaAte - agora) > 0) && !ehCanal()) {
    GLuint imagem=0; double instante=0;
    if (scrubbing || sobreBarra) {
      previaSeg = duracaoSeg * marcadorFrac;
      previaAte = agora + PLR_PREVIA_MS;
    }
    float alvoFrac=duracaoSeg > 0.0f
                   ? anim_clamp(previaSeg / duracaoSeg, 0.0f, 1.0f) : 0.0f;
    int previaReal=seekr_previa(duracaoSeg*alvoFrac,&imagem,&instante);
#ifdef __APPLE__
    // The Mac has no webOS video pipeline. Only when interacting with the bar,
    // use the catalog duration to try the real Seekr thumbnail. If it hasn't
    // arrived yet (or doesn't exist), show the title art as a VISUAL sample of
    // the layout; never confuse it with a frame obtained from Seekr.
    const char *artePrevia=NULL;
    if (!comVideo && c && duracaoDeMeta(c->meta)>1.0f) {
      seekr_duracao(duracaoSeg);
      if (!previaReal) previaReal=seekr_previa(duracaoSeg*alvoFrac,&imagem,&instante);
    }
    if (!previaReal && !comVideo && c && c->backdrop[0]) {
      artePrevia=artehero_url(c);
      imagem=tex_obter_hero(artePrevia);
      instante=duracaoSeg*alvoFrac;
    }
#endif
    if (previaReal || imagem) {
      // Compact preview, with a thin frame, tip at the chosen instant and time
      // separate from the bar. Near the edges the card pulls back, but the tip
      // follows the marker so as not to pretend the image belongs to another
      // instant.
      const float w=384.0f, h=216.0f;
      float alvoX=bx+bw*alvoFrac;
      float px=anim_clamp(alvoX-w*.5f,PLR_MARGEM,NV_TELA_W-PLR_MARGEM-w);
      float py=yBarra-h-78.0f;
      float pontaX=anim_clamp(alvoX,px+24.0f,px+w-24.0f);
      gfx_cor((GfxRect){px-8,py-8,w+16,h+16},0.045f,0,0,0,0.52f*a);
      gfx_cor((GfxRect){px-2,py-2,w+4,h+4},0.045f,
              0.78f,0.81f,0.84f,0.68f*a);
      gfx_tex_aspect_atual =
#ifdef __APPLE__
          artePrevia ? tex_aspecto(artePrevia) :
#endif
          0.0f;
      gfx_rect((GfxRect){px,py,w,h},imagem,GFX_CARD,
               0,0,0,0.045f,1,1,1,a);
      gfx_tex_aspect_atual=0.0f;
#ifdef __APPLE__
      if (!previaReal) {
        gfx_cor((GfxRect){px+14,py+14,258,34},0.25f,0,0,0,0.72f*a);
        TxtLinha aviso=txt_linha(TXT_PG_FIM,"Prévia visual no Mac",240,241,243,255);
        txt_desenhar_alpha(aviso,px+25,py+19,a);
      }
#endif
      for (int linha=0; linha<15; linha++) {
        float largura=26.0f-1.6f*linha;
        gfx_cor((GfxRect){pontaX-largura*.5f,py+h+linha,largura,1.5f},
                0,0.65f,0.68f,0.71f,0.70f*a);
      }
      for (int linha=0; linha<12; linha++) {
        float largura=21.0f-1.55f*linha;
        gfx_cor((GfxRect){pontaX-largura*.5f,py+h+linha,largura,1.5f},
                0,0.08f,0.09f,0.10f,0.95f*a);
      }
      char tempo[24]; fmtTempo(tempo,sizeof tempo,instante,0);
      TxtLinha marca=txt_linha(TXT_PLR_CORPO,tempo,248,249,251,255);
      txt_desenhar_alpha(marca,pontaX-marca.w*.5f,py+h+32.0f,a);
    }
  }

  // Format badges at the top right. They come from the STREAM, not from a
  // constant: both were fixed and advertised Dolby Vision on an HDR10 file and
  // Atmos on a stereo track. A badge that lies is worse than a missing badge,
  // because it is what the owner trusts to know whether they got the good
  // version.
  if (!statsVisivel) {
    const char *selos[3];
    int nSelos = 0;
    char res[16] = "";
    if (video_largura() >= 3840)      snprintf(res, sizeof res, "4K");
    else if (video_largura() >= 1920) snprintf(res, sizeof res, "HD");
    if (res[0]) selos[nSelos++] = res;
    // MEASURED on this TV, line from the log itself during playback of an MKV
    // that the addon advertised as Dolby Vision:
    //   [video] HDR do pipeline: HDR10 (fonte afirmava DV=1)
    // This was exactly the case where the badge lied.
    //
    // "Dolby Vision" only when the PIPELINE returned DolbyVision in videoInfo —
    // video_tem_dolby_vision no longer reads the addon's claim. It is MEASURED
    // that on this TV an MKV advertised as DV comes back HDR10; the badge said
    // Dolby Vision over an HDR10 stream, and the owner trusts it precisely to
    // know whether they got the good version. When the pipeline says HDR10, the
    // badge says HDR10 — staying silent would hide half of the answer.
    if (video_tem_dolby_vision())                  selos[nSelos++] = "Dolby Vision";
    else if (!strcasecmp(video_hdr(), "HDR10"))    selos[nSelos++] = "HDR10";
#ifdef __EMSCRIPTEN__
    else {
      // AVPlay doesn't confirm active HDR. It only identifies the selected source.
      const Stream *fonte = stream_item(stream_atual());
      const char *hdr = fonte ? badges_fonte_hdr(fonte->badges) : NULL;
      if (hdr) selos[nSelos++] = hdr;
    }
#endif
    if (video_tem_atmos())        selos[nSelos++] = "Dolby Atmos";

    // CLOCK and "Ends at", which is what the web puts in this corner
    // (.player-controls-top, playerScreen.js:5846). The quality badges are an
    // addition of the port and now go BELOW them, not in their place.
    //
    //   .player-clock    26/600 white 96%
    //   .player-ends-at  20/400 white 78%, right below
    float yRel = PLR_PAD_Y + desce;
    {
      time_t agoraT = time(NULL);
      struct tm lt;
      char hora[8], fim[32];
      localtime_r(&agoraT, &lt);
      strftime(hora, sizeof hora, "%H:%M", &lt);
      { double falta = duracaoSeg - posSeg;
        time_t t2 = agoraT + (time_t)(falta > 0.0 ? falta : 0.0);
        struct tm lf; char h2[8];
        localtime_r(&t2, &lf);
        strftime(h2, sizeof h2, "%H:%M", &lf);
        // i18n IN THE FORMAT: an assembled phrase doesn't match a key. It escaped the
        // first sweep of issue #12 because the "a" with a grave accent is written
        // as \xc3\xa0 and the literal is split in two — the search for an accented
        // word found neither of the two pieces.
        snprintf(fim, sizeof fim, i18n("Termina \xc3\xa0" "s %s"), h2); }
      TxtLinha lh = txt_linha(TXT_PG_RELOGIO, hora, 255, 255, 255, 255);
      TxtLinha lf = txt_linha(TXT_PG_FIM, fim, 255, 255, 255, 255);
      txt_desenhar_alpha(lh, NV_TELA_W - PLR_PAD_X - lh.w, yRel, ac * 0.96f);
      txt_desenhar_alpha(lf, NV_TELA_W - PLR_PAD_X - lf.w, yRel + lh.h + 2.0f,
                         ac * 0.78f);
      yRel += lh.h + 2.0f + lf.h;
    }

    { float sy = yRel + 16.0f;
      int i;
      // STAGGERED ENTRY. These badges already appeared one by one, but by accident:
      // the text rasterizer does at most TXT_POR_QUADRO lines per frame
      // (text.c:40, and there is a measured reason for that), so the third badge
      // arrived two frames after the first. Read on the TV this is a defect —
      // "vai aparecendo e mostrando um por um" (it keeps appearing and showing
      // one by one), in the owner's words.
      //
      // The fix is not to rush the rasterizer: it is to EMBRACE the staggering
      // and give it a curve. Each badge enters 90 ms after the previous one,
      // rising 10px and gaining opacity. What was an artifact becomes cadence,
      // and the raster delay is hidden inside the animation itself.
      float t0 = (float)(agora - ultimoInput) / 1000.0f;
      for (i = 0; i < nSelos; i++) {
        float ts = anim_clamp((t0 - i * 0.09f) / 0.26f, 0.0f, 1.0f);
        float e  = 1.0f - (1.0f - ts) * (1.0f - ts);   // desaceleracao
        TxtLinha l = txt_linha(TXT_MINI, selos[i], 236, 237, 242, 255);
        if (e > 0.004f)
          txt_desenhar_alpha(l, NV_TELA_W - PLR_PAD_X - l.w,
                             sy + (1.0f - e) * 10.0f, ac * 0.85f * e);
        sy += l.h + 6.0f;
      } }
  }

  // ON TOP OF EVERYTHING: the post-playback panel is the most recent on screen.
  // Anchored by the SAME base as the pause panel, so it doesn't fall on the bar.

  // THE SKIP BUTTON ALSO WITH THE CONTROLS UP. Until now it was only drawn in
  // the "clean playback" branch (a <= 0.005, above) — with the controls on
  // screen it disappeared, but KEPT THE FOCUS: any arrow inside the opening
  // raises the controls with skipFoco = 1, and the next OK skipped the opening
  // with no button in sight. Seen on the C9 on 22/09 (S1E2 of Imperfect Women:
  // the OK that should pause gave "seek para 149s", the end of the opening).
  // The position already follows `anim` (rises above the controls), only the
  // call was missing.
  desenharAcoesEpisodio();
}
