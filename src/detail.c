// Title detail screen, in the layout of the WEB APP (LOGGED-IN session).
//
// The port started by copying the Apple TV app, and every piece of that
// heritage has been handed back as the web app was MEASURED. What was left of
// it until now was everything below the fold — 236x63 season pills, an episode
// card with the text BELOW the thumbnail, "Trailers", "Como assistir" and
// "Sobre" sections. None of that exists on the web. What does exist, measured
// at 1920x1080 on the series "Silo" with the owner's profile:
//
//   1. The screen is ONE scrollable document 2144px tall. The hero takes the
//      first 1080 and SCROLLS along: there is no fixed header nor a centered
//      logo at the top. Going down does not "stretch" anything — it just
//      scrolls.
//   2. There are four sections: season tabs (269x80), row of episodes
//      (640x422 cards with the text INSIDE the thumbnail), information tabs
//      ("Criador e elenco | Avaliacoes | Mais como este | Trailer") and the
//      cast row (round 140 avatar).
//   3. Scrolling takes the top of the focused group to 33% of the usable
//      height (40% on the information tabs). This is in the web source
//      (DETAIL_ROW_FOCUS_TARGET) and was verified by measuring scrollTop in
//      the four groups.
//   4. When scrolling, the background art does NOT blur: it goes to 15%
//      opacity in 0.8s. The gaussian blur belonged to the Apple TV app.
#include "esqueleto.h"
#include "restricao.h"
#include "detail.h"
#include "episodios.h"
#include "fontepref.h"
#include "idioma.h"
#include "badges.h"
#include "imdbep.h"
#include "marco.h"
#include "ajustes.h"
#include "home.h"
#include "extras.h"
#include "trailer.h"
#include "video.h"
#include "protetor.h"
#include "trailerimdb.h"
#include "trailerapple.h"
#include "trailerytb.h"
#include "trailerfonte.h"
#include "player.h"
#include "agenda.h"
#include <stdlib.h>
#include "agendaui.h"
#include "vistoep.h"
#include "progresso.h"
#include "perfis.h"
#include "pessoa.h"
#include "streams.h"
#include "descoberta.h"
#include "diretor.h"
#include "gfx.h"
#include "botoes.h"
#include "vertudo.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "revela.h"
#include "layout.h"
#include "corviva.h"
#include "trocaarte.h"
#include "catalogo.h"
#include "seriealias.h"
#include "artehero.h"
#include "recomenda.h"
#include "recenviar.h"
#include "serieaud.h"
#include "seriefrases.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "ponteiro.h"
static void ponteiroDetalhe(int r, int c);   // ponteiro do Magic Remote (#99)

// Ceiling of items per section. 24 and not 8: one season of "Silo" has 10
// episodes and the array of 8 hid the last two — the list looked shorter than
// the series was.
// OLD ceiling: 24. Since the episode list is SINGLE (all seasons together, see
// irParaTemporada), 24 does not even cover an average series: from the third
// season on the episodes dropped out of focus and the season tab found nowhere
// to go.
#define N_ITENS    240
// SIX sections, but no title uses all six: a series lights up the first four
// and a movie lights up the last three. The ones that do not apply to the type
// return 0 in secaoN, and focus_mover SKIPS an empty row — so the enum order
// already delivers the right visual order in both cases, with no translation
// table in between:
//   series -> Seasons, Episodes, Tabs, Cast
//   movie  -> Cast, Trailers, Details
// "Recomendacoes" and "Comentarios" cards. They used to sit next to the
// functions that draw them, down below; they moved up because larguraItem and
// xItem, at the top, need them to position the new SECTIONS.
#define REL_CARD_W   212.0f
#define REL_CARD_H   318.0f
#define REL_CARD_GAP  32.0f

// Production company/network card: roughly double the web's
// `.detail-company-card` (180x70 CSS px) — on a 1080p TV the cards measure
// around this.
#define EST_CARD_W   240.0f
#define EST_CARD_H   100.0f
#define EST_GAP       18.0f
#define EST_TITULO_H  46.0f   // line of the series' own title
// MEASURED on the reference (TCL, 1920x1080): card 722x466, gap 25, corner 20.
// 722x466 was what was MEASURED on the TCL; the owner, looking at the C9 on
// 19/09/2026, said to shrink it ("ta gigante") — the same verdict as the
// detail buttons in 1.3.2. 600x340 keeps the proportion and the six lines of
// text with a leading of 30.
#define COM_CARD_W   600.0f
#define COM_CARD_H   340.0f
#define COM_PAD       24.0f
#define COM_CARD_GAP  22.0f
// Height of the HEADER of the two on-demand sections: the title line
// (TXT_HEADLINE, 38), the provenance line and the cost line (TXT_DET_META2,
// 23), with the same gaps that the modules' own header uses. A constant and
// not measured by txt_linha because it goes into alturaSecao, which runs in
// the stacking of every frame.
#define CHAMADA_H    124.0f
// Gap between the three audience charts. The same NV_DETF_SEC_GAP that
// separates movie sections: the three panels have their own header and read as
// three blocks, not as one block of three parts.
#define AUD_GAP       64.0f
// Split of the quotes | fact-sheet pair. 1040 is the width of the hero's text
// block (NV_DETW2_TEXTO_W) and of the "Detalhes do Filme", and the 592 left
// over is exactly the width at which the production sheet was drawn and judged
// (see the note at the end of seriefrases.c). 1040 + 96 + 592 = 1728, the
// whole strip.
#define FR_COL_W    1040.0f
#define FR_COL_GAP    96.0f

#define N_SECOES    13
#define N_ELENCO    6

static HomeItem item;
static int  aberto = 0, saindo = 0;
static int  idx = 0;                 // titulo atual dentro do acervo
// The IDENTITY of the open title, and a copy of it. See revalidarIdx.
static char idxImdb[24];
static CatItem idxCopia;
static int  idxTemCopia;
// Last catalog revision this page has already handled. See detail_atualizar.
static unsigned revistaVista;
// The type (series or not) with which the extras were requested in this
// opening. An item of uncertain type ("anime" from the AIOMetadata catalog)
// opens as a movie and /meta resolves it as a series later (descoberta.c,
// buscarEps): then the extras are re-requested via /tv and /shows. See the
// update loop.
static int extrasSerie;
static float t = 0.0f;               // 0 = card on the home, 1 = full screen
// Two states, not three: the hero (level 0) and the scrolled page (level 1).
// The intermediate level "card becomes full screen" only made sense while
// there was a card; on the web the screen is born full.
static int  nivel = 0;
// Person sheet on top of the title screen. It is not one more `nivel` because
// it is not a state of the SAME page: it is another screen, which appears and
// leaves whole.
static int  pessoaAberta;
static int  pessoaFoco;
// First visible ROW of the filmography. The grid has 6 per row and two rows
// fit on screen; without this the rest of the credits was cut off without
// warning.
static int  pessoaLinha;
static int  pedAbrir = -1;
// Focus INSIDE the "Mais como este" tab, which is its own vertical list and
// not one of the horizontal rows of focus.c.
static int  relFoco;
// Season chosen in the per-episode rating panel (index into extras).
static int  ratTemp;
// 1 after ratTemp was reconciled with the PAGE's season using the Trakt list
// already loaded. Zero while the list has not arrived — see detail_atualizar.
static int  ratSinc;
#define PES_FOTO_W   280.0f
#define PES_FOTO_H   420.0f
#define PES_COL_X    (NV_DETP_X + PES_FOTO_W + 56.0f)
#define PES_CARD_W   212.0f
#define PES_CARD_H   318.0f
#define PES_CARD_GAP  32.0f
#define PES_POR_LINHA  6

static int  botao = 0;      // botao em foco no hero
static int  pedReproduzir = 0, pedMarcar = 0, pedFontes = 0;
// Mark as WATCHED. Separate from pedMarcar, which is "add to the list".
static int  pedAssistido = 0;
static int  pedDoInicio = 0;         // botao "Reproduzir desde o inicio"
static Uint32 okDesceEm = 0;
// HOLD ON AN EPISODE CARD OR SEASON TAB (Roro, 2026-12-07: "you can hold it
// however long you want and nothing happens until you release"). The menu now
// opens AT the threshold, like the Home poster, and a ring fills on the card
// while the key is down. holdVis is the eased ring (0..1) and holdPeso fades the
// whole cue in after a short delay, so a plain tap never flashes it.
static float holdVis = 0.0f, holdPeso = 0.0f;
#define DET_HOLD_ATRASO_MS 140

static float pg = 0.0f;              // 0..1: hero -> pagina rolada
static Foco foco;
static float animFoco[N_SECOES][N_ITENS];
// FOCUS EASES ON THE HERO BUTTONS TOO. They were binary (focused or not), so
// moving left/right on the title page snapped scale, fill and ink in one frame,
// while the sections below, the top bar and the player all ease (Roro, 1.5.62:
// "it feels like the animation jumps through the navigation"). focoBtnA[] is
// the same spring as the rest of the app (NV_MOLA_FOCO), and each button is
// drawn as its rest skin with the focus skin faded in on top at `f`, at a
// scale that grows with `f`. btnEscalaF hands that scale to the drawing
// functions (-1 = use their own focused/rest flag).
#define DET_NBTN_ANIM 16
// Shuffle pick (see temSorteio); 0 = none.
static int sorteioT, sorteioE;
static float focoBtnA[DET_NBTN_ANIM];
// 1.6 info tabs: how much each tab is the chosen one (accent underline).
static float abaSelA[8];
// 1.6: how much each section row is THE focused row (rows not in focus dim).
static float linhaFocoA[16];
static float btnEscalaF = -1.0f;
static float scrollSec[N_SECOES];    // HORIZONTAL scroll of each row
static float scrollY = 0.0f;         // rolagem VERTICAL do documento
// Speed of the scroll's 2nd-order spring (anim_mola2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that
// was here started at maximum speed and the first frame already jumped 12%.
static float velSec[N_SECOES], velY = 0.0f;
// Episode thumbnail and related poster arriving: they fade in over the
// skeleton instead of swapping in a single frame (revela.h). One record per
// column.
#define DET_REV_EP 64
static RevelaArte revEp[DET_REV_EP], revRel[8];
// TRAILER IN THE BACKGROUND (trailer.h). `trailerDesde` is the instant the
// page settled, so the autoplay waits for the person to read before the art
// turns into video; `trailerTentado` guarantees one attempt per opening (the
// video ends, the art comes back and stays); `trailerFade` is the art -> video
// blend.
static Uint32 trailerDesde = 0;
static int    trailerTentado = 0;
// TRAILER BUTTON: when OK asked for it (0 = no request) and until when the
// "no trailer" banner shows. The lookups may still be on their way when OK
// arrives: detail_atualizar opens it as soon as there is a source.
static Uint32 botaoTrailerPedido, semTrailerAte;
// WHY NO TRAILER, on the notice itself (Roro, 09/12: The Dark Knight, the new
// Spider-Man and Werwulf found nothing, and the sandbox can't reach Apple or
// IMDb to see why). One line per source, readable in a photo of the TV.
static char semTrailerPorque[200];
static Uint32 ytLancadoEm;
static void semTrailerMotivo(const char *yt) {
  const CatItem *ci = cat_item(idx);
  const char *id = ci ? ci->imdb : "";
  snprintf(semTrailerPorque, sizeof semTrailerPorque, "Apple: %s  ·  IMDb: %s  ·  YouTube: %s",
           trailerapple_motivo(id), trailerimdb_motivo(id), yt);
  printf("[trailer] detalhe: sem trailer para %s: %s\n", id, semTrailerPorque);
  fflush(stdout);
}
// autoplay LADDER WITH A DEADLINE on Samsung: the open source (TRF_APPLE,
// TRF_YOUTUBE from trailerfonte.h), 0 = nothing open, -1 = ladder exhausted. Before, the page opened Apple and waited
// forever — log 1646 shows the HLS requested and no line after it. Now,
// without `playing` within NV_TRAILER_PREPARA_MS (or on error), it closes,
// logs and tries the next rung once.
static int    trailerEtapa = 0;
static Uint32 trailerPrazo = 0;
static int    pediuMenu = 0;   // LEFT on the edge: close AND open the bar (see app.c)
static float  trailerFade = 0.0f;
// TRAILER CINEMA MODE (owner, 21/09/2026, with the photo of the other app:
// "when the trailer starts playing lower the title art and leave it like
// that"). With the trailer playing, the hero's text block drops down and fades
// and only the logo stays, small, in the bottom-left corner. Any key brings the
// block back (the trailer keeps going); Back closes the trailer without
// leaving the page.
static float  trailerCopy = 0.0f;      // 0 = block in place, 1 = only the logo below
static int    trailerCopyOculta = 0;   // the intent; trailerCopy is the spring
static void trailerPedido(const char *u);
// The SOURCE of trailer `k` for this page, in the format trailer_abrir
// expects: URL (Apple HLS on both targets, IMDb MP4 on LG) or YouTube id
// (Samsung, TMDB list). NULL when there is none yet — or when there will be
// none, and then it logs once per page. `*qual` receives the chosen TRF_*.
//
// The ORDER comes from the "Fonte do trailer" setting (trailerfonte.h).
// Automatic: Apple, and only after Apple RESPONDS the next one — otherwise
// IMDb/YouTube would always win by arriving first. On Samsung YouTube is the
// fallback and not first: the embed falls into "Video player configuration
// error" (file:// wgt, no Referer; #82/#86 on the AU7000).
//
// NO "WITH SOUND -> YOUTUBE". Up to 965bea2 the Samsung full screen skipped
// Apple (video only, trailerapple.c varianteMidia) in pursuit of YouTube's
// sound; the owner decided (22/09/2026) "trailer stays muted": the full screen
// follows the same order as the background, and trailer.c forces mute on that
// target.
static int trailerSemFonteLogado = 0;
// 1 while asking for the MUTED background trailer: IMDb is left out where it
// cannot be muted (trailerfonte_imdb_mudo).
static int fonteMuda = 0;
static const char *trailerFonte(int k, int *qual) {
  const CatItem *ci = cat_item(idx);
  TrailerCandidatos c;
  const char *u = NULL;
  int q = 0, aj = trailerfonte_ajuste(), tz = trailerfonte_tizen();
  TrailerDecisao d;
  memset(&c, 0, sizeof c);
  if (qual) *qual = 0;
  if (ci && ci->imdb[0]) {
    c.apple = trailerapple_url(ci->imdb);
    c.appleRespondeu = trailerapple_respondeu(ci->imdb);
    // IMDb also on Samsung when the build has a way to ask (#136):
    // MP4 straight in the app's <video>, before the YouTube iframe.
    if ((!tz || trailerfonte_imdb_tizen()) && (!fonteMuda || trailerfonte_imdb_mudo())) {
      c.imdb = trailerimdb_url(ci->imdb, NULL);
      c.imdbRespondeu = trailerimdb_respondeu(ci->imdb);
    } else c.imdbRespondeu = 1;
  } else c.appleRespondeu = c.imdbRespondeu = 1;   // without an id there is nothing to wait for
#ifdef __EMSCRIPTEN__
  if (k >= 0 && k < extras_n_trailers() && extras_trailer_yt(k)[0]) c.youtube = extras_trailer_yt(k);
  else if (extras_n_trailers() > 0 && extras_trailer_yt(0)[0]) c.youtube = extras_trailer_yt(0);
#else
  (void)k;
#endif
  c.youtubeRespondeu = !extras_carregando();
  d = trailerfonte_escolher(aj, tz, &c, &u, &q);
  if (d == TRF_ABRE) { if (qual) *qual = q; return u; }
  if (d == TRF_NENHUMA && !trailerSemFonteLogado && !fonteMuda) {
    trailerSemFonteLogado = 1;
    printf("[trailer] detalhe: sem trailer (ajuste %d, apple %s, imdb %s, youtube %s)\n", aj,
           c.apple ? "tem" : c.appleRespondeu ? "sem" : "?",
           tz && !trailerfonte_imdb_tizen() ? "n/a" : c.imdb ? "tem" : c.imdbRespondeu ? "sem" : "?",
           !tz ? "n/a" : c.youtube ? "tem" : "sem");
    fflush(stdout);
  }
  return NULL;
}
// The URL that source `qual` has for the title right now, or NULL. It is the
// next rung of the background's deadline (detail_atualizar): there the order
// has already been decided, it only remains to know whether that source has
// anything to play.
#ifdef __EMSCRIPTEN__
static const char *trailerUrlDaFonte(int qual) {
  const CatItem *ci = cat_item(idx);
  switch (qual) {
    case TRF_APPLE: return ci && ci->imdb[0] ? trailerapple_url(ci->imdb) : NULL;
    case TRF_IMDB:  return ci && ci->imdb[0] && trailerfonte_imdb_tizen() ? trailerimdb_url(ci->imdb, NULL) : NULL;
    case TRF_YOUTUBE:
      return extras_n_trailers() > 0 && extras_trailer_yt(0)[0] ? extras_trailer_yt(0) : NULL;
    default: return NULL;
  }
}
#endif
static int temporada = 0;            // CHOSEN season (not the focused one)
// Rest of the focus on the seasons row, to switch season when STOPPING on a
// pill instead of at every pill passed through.
// Episode the season tab POINTS to. The episode row's scroll uses this index
// while the focus is on the seasons row — before, switching season dragged the
// FOCUS to the episode, and with that the D-pad left the tabs row: it was not
// possible to get past the second season.
static int    epAncora = 0;
// Comments: 0 = of the SERIES, 1 = of the EPISODE. It is the selector the
// reference puts under "Avaliações do Trakt". On a movie it does not exist and
// is pinned to 0.
static int comentEp = 0;
// THE COMMENTS' EPISODE: the last one the focus stepped on in the episode row
// (season/number), 0 while the focus has not been through there. The owner
// (20/09/2026): "nao ta seguindo o episodio selecionado" — episodioAlvo() only
// reads the focus WHILE it is in the row; going down to the cards the focus
// has already left there and the logic fell back on "retomar"/"proximo", which
// is another episode.
static int comEpT = 0, comEpE = 0;
// See ancorarNoAlvo.
static int ancoraManual, ancoraT, ancoraE;
static unsigned ancoraRev;
static int abaInfo = 0;              // aba de informacao escolhida

// THE TWO SECTIONS THAT ONLY LOAD WHEN SOMEONE ENTERS THEM.
//
// serieaud costs 1 request of the series' /stats PLUS 1 per episode (ceiling
// 24); seriefrases costs 2 (one SPARQL on Wikidata, one Wikiquote parse).
// Neither can go out when the page opens: most visits to a title never scroll
// down to here, and whoever just wants to press "Reproduzir" would pay 25
// round trips for nothing. The discipline is the one the comments section
// already has for EPISODE comments (extras.h): the content that costs is only
// requested — and only DRAWN — when the person chooses to see it.
//
// "Choosing to see" here is the FOCUS ENTERING the section, and not it
// appearing on screen. The difference matters because on this page there is
// no free scrolling: the scroll chases the focused section, so the section
// below stays half visible the whole time the focus is on the one above.
// Firing on visibility would make the 25 requests just because someone is
// looking at the tabs.
//
// Until it is entered, the section shows the HEADER (title + provenance + the
// cost) and nothing more. It is not decoration: the two modules draw "no data"
// with an empty list and no thread in flight, and that sentence would be a LIE
// before the first request — the app would be saying the title has no quotes
// without ever having asked.
static int audAberta;         // the season opened below has already been requested
static int audTempAberta = -1;// NUMBER of the season that audAberta describes
// Last season NUMBER the page showed. It serves two things at once: closing
// the audience when the choice changes and keeping the pill grid of the
// "Avaliações" tab on the SAME season as the charts.
static int audTempVista = -1;
static int frasesAberta;
// Height MEASURED on the last draw. The two modules only say how much they
// occupied AFTER drawing (it is each panel's return value), and the stacking
// needs the number beforehand. One frame of delay is the price, and it only
// shows on the two state changes that exist (header -> loading -> ready),
// never per frame: the quotes section is the last in the document (it only
// moves docFim) and the audience one only changes height with the focus INSIDE
// it, where the scroll already aims at its top, which does not move.
static float audAlt[3] = { 380.0f, 402.0f, 484.0f }, frasesAlt = 520.0f;
// HEIGHT FLOOR OF EACH BAND, and it is not cosmetic — it is what prevents the
// one serious defect that height-measured-on-the-last-draw can cause.
//
// MEASURED in the capture (tests/detail_secoes_shot.sh, 1920x1080): with the
// whole season in hand the arc takes 380, the radar 402 and the fingerprint
// 484. The three are dominated by fixed constants of the module (the chart box
// measures 210, 200 and 200) — what varies with the content is a few footer
// lines, and always UPWARD.
//
// THE DEFECT THIS FIXES showed up in the capture of the "loading" state: in the
// frame where the band switches from empty to full, the stacking still uses the
// previous frame's height (~140, that of the empty notice) and the RADAR'S
// HEADER was drawn OVER the arc curve. It is the same accident the Trakt
// section already had against the cast avatars, and a single frame of it is
// enough for the person to see two overlapping texts when entering the section.
//
// With the floor, the empty band RESERVES the space the chart will occupy —
// which is the same discipline as the episode and cast skeletons in this file
// ("occupies exactly the final coordinates, so the response only fills in and
// does not shift the page"). The measurement can only make the band GROW.
static const float AUD_PISO[3] = { 380.0f, 402.0f, 484.0f };
// 1 when row `r` is one of the three audience bands. Becomes an index into
// audAlt with `r - SEC_AUD_ARCO`.
#define EH_AUD(r) ((r) >= SEC_AUD_ARCO && (r) <= SEC_AUD_DIGITAL)

// The four web sections, with the top of the GROUP in document coordinates —
// and not a stack of summed heights, which was the Apple TV app's model. The
// positions are fixed because on the web they are too: the document has a
// known size and scrolling only changes how much of it you see.
// THE AUDIENCE IS THREE ROWS AND NOT ONE, and this came from the capture, not
// from the design: the three charts stacked measure ~1290 px and the screen is
// 1080. This page's scroll chases the TOP of the focused row (33% of the usable
// height) and nothing else — inside a row the D-pad only moves horizontally.
// With the three in a single row, the radar and the fingerprint were BELOW THE
// FOLD with no way to reach them: a reachable section whose greater part was
// unreachable. Three rows give the D-pad the missing step, and each descent
// brings the next one to the same 33%. It is also the grammar of the rest of
// the page: one focusable row per band.
//
// SEC_AUDIENCIA and SEC_FRASES came in LATER and their position in the enum is
// not arbitrary: the enum order IS the D-pad order and the movie's stacking
// order (recalcularLayout walks 0..N_SECOES). Audience sits right below the
// tabs slot because it is the continuation of what the "Avaliações" tab
// starts — numbers for this season.
//
// FRASES MOVED UP ABOVE "Detalhes do Filme" on 16/09, at the owner's request
// looking at the running screen: "quotes pode ser pra cima do movie details".
// It had been put LAST with the argument of being the only section that holds
// for both types and the only one whose source is neither Trakt nor TMDB —
// provenance, which is an architect's criterion and not that of whoever is
// watching. Read the other way the argument flips: a famous line is about the
// MOVIE, and "Detalhes do Filme" is the technical sheet, the natural footer of
// any title page. A technical sheet does not deserve to come before a
// memorable line.
//
// The SERIES order does not change with this: that path stacks section by
// section with an explicit topoSec in recalcularLayout, and SEC_DETALHES does
// not even exist there.
typedef enum { SEC_TEMPORADAS, SEC_EPISODIOS, SEC_ABAS_INFO, SEC_ELENCO,
               SEC_AUD_ARCO, SEC_AUD_RADAR, SEC_AUD_DIGITAL,
               SEC_TRAILERS, SEC_RELACIONADOS, SEC_COMENTARIOS,
               SEC_ESTUDIOS, SEC_FRASES, SEC_DETALHES } TipoSecao;
// Defined further on, together with the rest of the catalog queries; declared
// here because recalcularLayout, cabecalhoDe and nAvaliaveis, all above it,
// need to tell series from movie.
static int ehSerie(void);
static int foraDaAbaFilme(int r);   // 1.6.24 movie tabs, see pgAbasFilme
static int pgAbasFilme(void);
// 1.6.1 CLEAN EPISODE CARDS (Settings > Title page): a 16:9 picture with
// nothing on it, number + name and runtime + ratings BELOW it, four to a row
// instead of three. The synopsis comes up over the picture of the focused
// card only. Off = the 640x414 card with all the text over the still.
static int epLimpo(void)       { return ajustes_ep_finos(); }
static float epW(void)         { return epLimpo() ? 480.0f : NV_DETP_EP_W; }
static float epThumbH(void)    { return epLimpo() ? 270.0f : NV_DETP_EP_THUMB_H; }
static float epH(void)         { return epLimpo() ? 366.0f : NV_DETP_EP_H; }
static float epPasso(void)     { return epLimpo() ? 508.0f : NV_DETP_EP_PASSO; }
static float alturaCabComentarios(void);
static int temporadaEm(int c);
static int epAbsoluto(int c);
static int epVisiveis(void);
static float baseDaAbaAtiva(void);
// THE SEASON CHOSEN ON THE PAGE, translated to the extras.h index.
//
// These are two different counts and mixing them is the same defect that
// tests/detail_eps.sh guards for the episode row: `temporada` is the position
// of the PILL (0,1,2...) and extras keeps the seasons in the order Trakt
// returned them, without the "Especiais" (extras.c filters `number > 0`). In a
// series with specials the two indices diverge by one, and the chart would come
// out with the right look and the episodes of another season.
//
// Returns -1 when the chosen season is not in the Trakt list — and then the
// audience section does not exist, because there is no episode at all to plot.
static int audTemp(void) {
  int alvo, t, n = extras_n_temporadas();
  if (!ehSerie() || n <= 0) return -1;
  // THE CHARTS' SEASON IS THE "AVALIACOES" TAB'S (owner, 20/09/2026: "ao
  // mexer no rating logo acima do grafico ele tem que mudar junto"). The tab
  // follows the page when the page changes (reconciliation further below) and
  // can move on its own with left/right; the charts follow the tab, which is
  // what sits right above them.
  if (ratSinc && ratTemp >= 0 && ratTemp < n) return ratTemp;
  alvo = temporadaEm(temporada);
  for (t = 0; t < n; t++) if (extras_temporada_numero(t) == alvo) return t;
  return -1;
}
// Per-episode rating for the CHARTS (the Ratings tab's grid and the Quality
// arc): IMDb's when Settings > Ratings > Chart ratings says IMDb (the default,
// Roro 2026-12-07) and IMDb has one; otherwise Trakt's. `fonteImdb` (optional)
// says which one came back.
static int notaEpGrafico(int t, int i, int *fonteImdb) {
  const CatItem *ci = cat_item(idx);
  if (fonteImdb) *fonteImdb = 0;
  if (ci && ajustes_notas_grafico_imdb()) {
    int n = imdbep_nota(ci->imdb, extras_temporada_numero(t), extras_ep_numero(t, i));
    if (n > 0) { if (fonteImdb) *fonteImdb = 1; return n; }
  }
  return extras_ep_nota(t, i);
}

// Opens (or switches) the audience for the season of audTemp(). The ratings are
// already in memory; serieaud_abrir on the same season is cheap.
static void abrirAudiencia(void) {
  int t = audTemp();
  const CatItem *ci = cat_item(idx);
  if (ci && ci->imdb[0] && t >= 0) {
    int numeros[EX_EP_MAX], notas[EX_EP_MAX];
    int i, n = extras_n_eps(t);
    if (n > EX_EP_MAX) n = EX_EP_MAX;
    for (i = 0; i < n; i++) {
      numeros[i] = extras_ep_numero(t, i);
      notas[i]   = extras_ep_nota(t, i);
    }
    serieaud_abrir(cat_id_fonte(ci), extras_temporada_numero(t), numeros, notas, n);
    // IMDb's ratings come in after the panel opened: refreshed every call.
    { int algumImdb = 0, fi;
      for (i = 0; i < n; i++) { notas[i] = notaEpGrafico(t, i, &fi); algumImdb |= fi; }
      // Asked for IMDb and got none: say so (2 = unavailable, 3 = loading).
      if (!algumImdb && ajustes_notas_grafico_imdb())
        algumImdb = imdbep_carregando(ci->imdb, extras_temporada_numero(t)) ? 3 : 2;
      serieaud_notas(extras_temporada_numero(t), notas, n, algumImdb); }
    audAberta = 1;
    audTempAberta = extras_temporada_numero(t);
  }
}
// The comments row is defined together with its drawing, down below, but the
// column count and the item width — which sit up here — need to ask how many
// pills and how many cards it has.
#define COM_PILL_GAP  16.0f
static const char *COM_ROT[2];
static const char *rotuloPilulaCom(int k);
static int   nPilulasCom(void);
static int   nCartoesCom(void);
static float larguraPilulaCom(const char *rot);
static int  secaoN(int r);
static float alturaSecao(int r);

// DOCUMENT LAYOUT, recalculated every frame.
//
// Two different laws, on purpose:
//
// SERIES — ABSOLUTE coordinates measured on the device (NV_DETP_G_*). They do
// not become flow. The comment at detail.h:70 records what happened when
// someone tried to deduce them by summing heights: the scroll hit the ceiling
// too early and the cast row stopped half a screen out of place.
//
// MOVIE — STACKED. The movie sections (Cast, Trailers, Details) have a height
// that depends on content, and there is no device measurement to copy. Here
// the top of each is the sum of what came before, which is how the web really
// behaves: the block that does not exist takes no height.
//
// `topoSec` is the top of the GROUP (the header line). The content starts at
// `conteudoSec`, and it is IT that is the scroll target — the web aims at the
// top of the RAIL, not of the group (focusInList, metaDetailsScreen.js:7936).
static float topoSec[N_SECOES], conteudoSec[N_SECOES], alvoSec[N_SECOES];
static float docFim = NV_DETP_FIM;

// Section header: only the movie has one. On the series the "Temporadas" label
// is drawn by the old path, and "Elenco" would repeat the "Criador e elenco"
// tab right above (see detail.c:1611).
static const char *cabecalhoDe(int r) {
  // TRAILERS IS THE EXCEPTION on the series (#123): the row came in stacked
  // below the audience bands and there is no tab above it saying what it is.
  if (ehSerie()) return r == SEC_TRAILERS ? "Trailers" : NULL;
  // Movie tabs: a one-section tab is already named by its tab ("Cast" under
  // "Cast & Crew" said it twice). Details keeps its headers: it gathers several.
  if (pgAbasFilme() && (r == SEC_ELENCO || r == SEC_TRAILERS || r == SEC_RELACIONADOS))
    return NULL;
  switch (r) {
    case SEC_ELENCO:   return "Elenco";
    case SEC_TRAILERS:     return "Trailers";
    case SEC_RELACIONADOS: return "Recomendações";
    // No section header: the section itself already opens with "trakt Comentários"
    // and the subtitle "Avaliações do Trakt". With both, TWO titles came out
    // stacked saying the same thing.
    case SEC_COMENTARIOS:  return NULL;
    // On the series the title comes out INSIDE the section (desenhaEstudios),
    // because its sections do not carry a header — same reason as the "trakt
    // Comentarios".
    case SEC_ESTUDIOS:     return "Estúdios";
    case SEC_DETALHES:     return "Detalhes do Filme";
    // The two below carry their own title INSIDE the panel (the modules draw
    // "Arco de qualidade"/"Frases" with the provenance line right below, which
    // is the part that cannot be separated from the title). An external header
    // would be the same name twice, as already happened with the comments.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_FRASES:       return NULL;
    default:           return NULL;
  }
}

// THE SEASON TAB IS A FILTER AGAIN. Issue #35.
//
// The list was SINGLE (all seasons joined, sorted) and the tab only took the
// focus to that season's first episode. The reason for that was the delay:
// switching tabs requested the season from the network. That reason NO LONGER
// EXISTS — desc_episodios ignores the season number and brings the whole
// series in a single request ("A lista agora e UNICA e cobre todas as
// temporadas, entao ter qualquer episodio deste titulo ja basta"). With
// everything in memory, filtering the row is VIEW work: no network, no
// rebuild, no delay to bring it back.
//
// What the reporter describes is the side effect that was left: in a
// three-season series the row showed twelve cards in a row and moving right
// from T1E4 fell onto T2E1 without the tab saying anything. The tab became
// decoration.
//
// COLUMN IS RELATIVE, cat_episodio() is ABSOLUTE. Everyone who reads the row
// goes through epAbsoluto(); whoever counts, through epVisiveis().
static int epAbsoluto(int c) {
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i, j = 0;
  if (c < 0) return -1;
  // Without a season list there is no possible filter: the row is the raw list.
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nTemporadas < 1) return c < n ? c : -1; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (e && e->temporada == alvo && j++ == c) return i;
  }
  return -1;
}

static int epVisiveis(void) {
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i, q = 0;
  if (n < 1) return 0;
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nTemporadas < 1) return n; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (e && e->temporada == alvo) q++;
  }
  return q;
}

// Switching tabs now RESTARTS the row, because it started showing something
// else. The anchor stops being a position in the middle of the joined list and
// is always the beginning.
static void irParaTemporada(int c, int moverFoco) {
  (void)c;
  epAncora = 0;
  foco.colunaLembrada[SEC_EPISODIOS] = 0;
  if (moverFoco && epVisiveis() > 0) { foco.fileira = SEC_EPISODIOS; foco.coluna = 0; }
}

// Movie with no cast yet, with the meta in flight. It is the only case in
// which an empty section takes up height (see recalcularLayout) and gets a
// skeleton.
static int elencoCarregando(void) {
  const CatItem *ci = cat_item(idx);
  return !ehSerie() && !foraDaAbaFilme(SEC_ELENCO) &&
         ci && ci->nElenco == 0 && desc_episodios_carregando(idx);
}

// Same idea for the movie's RECOMMENDATIONS: the section exists and is empty
// because Trakt has not responded yet, not because there is nothing to show.
// Without this the page reserved zero height and the whole block was born out
// of nothing when the response arrived, pushing what was below under the
// remote control.
static void desenhaEsqueletoRelacionados(float y, float a);

static int relacionadosCarregando(void) {
  return !ehSerie() && !foraDaAbaFilme(SEC_RELACIONADOS) &&
         extras_n_relacionados() == 0 && extras_carregando();
}

static void recalcularLayout(void) {
  int r;
  if (ehSerie()) {
    // The first four come from ABSOLUTE MEASUREMENT on the reference; they are not
    // a stacking. The ones below (comments) are. They sit after the cast, whose
    // height is known.
    static const float G[N_SECOES] = {
      NV_DETP_G_TEMP, NV_DETP_G_EP, NV_DETP_G_ABAS, NV_DETP_G_ELENCO, 0, 0
    };
    float y;
    for (r = 0; r < N_SECOES; r++) {
      topoSec[r] = conteudoSec[r] = G[r];
      alvoSec[r] = (r == SEC_ABAS_INFO) ? NV_DETP_ALVO_ABAS
                                        : NV_DETP_ALVO_FILEIRA;
    }
    docFim = NV_DETP_FIM;
    // TRAKT SECTION ON THE SERIES: stacked below the cast, as in the reference.
    // It was the "falta a secao do trakt na de series" — it existed only on
    // movies.
    //
    // The base of the CAST comes from the SERIES measurements, not from
    // NV_DETF_EL_ALT (193), which is the height of the MOVIE's cast row — that
    // is what I used before and why the Trakt section landed ON TOP of the
    // avatars.
    //
    // The stacking is: top of the row (EL_Y) + avatar + the gap to the name +
    // the gap from the name to the role + the role line. Plus ONE line of
    // slack because a long name wraps onto two ("Geneva Robertson-Dworet" in
    // the owner's own capture) and pushes the role down.
    y = baseDaAbaAtiva() + NV_DETP_EL_GAP_TRAKT;
    // THE THREE AUDIENCE BANDS come before the comments, stacked by the same
    // rule: they are born where the active tab ends and push what comes after.
    // Height from the last draw (see audAlt), because each chart only says how
    // much it occupied after being drawn.
    for (r = SEC_AUD_ARCO; r <= SEC_AUD_DIGITAL; r++) {
      topoSec[r] = conteudoSec[r] = y;
      if (secaoN(r) <= 0) continue;
      y += alturaSecao(r) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    // TRAILERS ON THE SERIES (#123), in the position the enum already gave them
    // (after the audience, before the comments — the D-pad order). With a
    // header, as on the movie: the top of the group is the title line, the
    // content below.
    topoSec[SEC_TRAILERS] = conteudoSec[SEC_TRAILERS] = y;
    if (secaoN(SEC_TRAILERS) > 0) {
      conteudoSec[SEC_TRAILERS] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = conteudoSec[SEC_TRAILERS] + alturaSecao(SEC_TRAILERS) + NV_DETF_SEC_GAP;
      { float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
        if (fim > docFim) docFim = fim; }
    }
    topoSec[SEC_COMENTARIOS] = conteudoSec[SEC_COMENTARIOS] = y;
    if (secaoN(SEC_COMENTARIOS) > 0) {
      y += alturaSecao(SEC_COMENTARIOS) + NV_DETF_SEC_GAP;
      float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
      if (fim > docFim) docFim = fim;
    }
    // Studios/networks stack AFTER the comments, as on the web
    // (renderCompanySections builds the section at the end of the page body).
    topoSec[SEC_ESTUDIOS] = conteudoSec[SEC_ESTUDIOS] = y;
    // STUDIOS STOPPED BEING THE LAST and so started to ADVANCE `y`. Before it
    // only measured its own end for docFim; with the quotes section below, not
    // advancing here put the two at the same top — the same defect the Trakt
    // section already had against the cast avatars.
    if (secaoN(SEC_ESTUDIOS) > 0) {
      y += alturaSecao(SEC_ESTUDIOS) + NV_DETF_SEC_GAP;
      float fim = y + NV_DETF_PAD_FIM - NV_DETF_SEC_GAP;
      if (fim > docFim) docFim = fim;
    }
    topoSec[SEC_FRASES] = conteudoSec[SEC_FRASES] = y;
    if (secaoN(SEC_FRASES) > 0) {
      float fim = y + alturaSecao(SEC_FRASES) + NV_DETF_PAD_FIM;
      if (fim > docFim) docFim = fim;
    }
    return;
  }
  { float y = NV_DETF_HERO_FIM;
    for (r = 0; r < N_SECOES; r++) {
      float h;
      topoSec[r] = conteudoSec[r] = y;
      alvoSec[r] = NV_DETP_ALVO_FILEIRA;
      // An absent section takes no height — except the CAST while the movie's meta
      // loads: the row reserves the place and gets the skeleton, so the page
      // does not jump when the actors arrive.
      if (secaoN(r) <= 0 && !(r == SEC_ELENCO && elencoCarregando()) &&
          !(r == SEC_RELACIONADOS && relacionadosCarregando())) continue;
      if (cabecalhoDe(r)) {
        conteudoSec[r] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
        y = conteudoSec[r];
      }
      h = alturaSecao(r);
      y += h + NV_DETF_SEC_GAP;
    }
    // REAL end of the document, not the series' 2473: a movie is much shorter and
    // copying that number would let the page scroll far past the end.
    docFim = y - NV_DETF_SEC_GAP + NV_DETF_PAD_FIM;
    if (docFim < NV_TELA_H) docFim = NV_TELA_H; }
}

// The tabs are DYNAMIC, as on the web: renderSeriesInsightSection
// (metaDetailsScreen.js:3751) only adds "Mais como este", "Trailer" and
// "Colecao" when the corresponding list has items, and hides the whole bar
// when only one tab is left. The port pinned all four and the last three all
// fell into "Sem informacao para esta aba." — which is exactly what the web
// avoids by not showing the tab.
//
// Here there are two: cast (always) and ratings (when there is a rating).
// Similar and trailer have no source in this port; when they do, they enter
// this table.
typedef enum { ABA_ELENCO, ABA_AVALIACOES, ABA_TRAILERS, ABA_RELACIONADOS,
               ABA_COLECAO, ABA_COMENTARIOS, ABA_DETALHES, ABA_NFIXAS } AbaInfoId;
// THE LABELS ARE THE DEVICE'S, and not the web's. Read from the bar of the
// series "Furious" on the TCL: "Direção e Elenco | Avaliações | Recomendações
// | Trailer". "Criador e elenco" and "Mais como este" came from NuvioWeb and
// do not exist there.
//
// "Coleção" and "Comentários" stay: they are data this port HAS and that the
// reference bar did not show on that title (it hides tabs without content, and
// the measured series had neither a collection nor comments). Removing both
// would hide what the app already knows how to show.
static const char *ABA_ROTULO[ABA_NFIXAS] = {
  "Direção e Elenco", "Avaliações", "Trailers", "Recomendações", "Coleção",
  "Comentários", "Detalhes"
};

// 1.6 TITLE PAGE AS TABS (Settings > Title page, "Página do título em abas").
// On a series the page used to be one long scroll: episodes, the Cast /
// Ratings / More like this tabs, then audience charts, trailers, comments,
// studios and quotes stacked below. With this on, those stacked sections live
// behind a last "Details" tab, so the page below the episodes only ever shows
// the ONE tab you chose. Nothing is rebuilt: the sections keep their own
// drawing, focus and requests; they just exist (secaoN > 0) only while Details
// is the chosen tab, and they stack from right under the tab bar.
static int pgAbas(void) { return ajustes_pagina_abas() && ehSerie(); }
// 1.6.24 MOVIE PAGE AS TABS (same setting; Roro's pick 2026-12-11). The movie
// page stacked Cast, Trailers, Recommendations, Comments, Studios, Quotes and
// the technical sheet one under another. With the setting on, a tab bar comes
// right under the hero (Cast | Trailers | Recommendations | Comments |
// Details) and only the chosen tab's sections exist (secaoN > 0); the movie's
// own stacking in recalcularLayout then places them right under the bar, with
// their usual headers and drawing. The SEC_ELENCO slot never swaps content on
// a movie: each tab owns real sections.
static int pgAbasFilme(void) { return ajustes_pagina_abas() && !ehSerie(); }
static int abaIdDe(int c);
static int nLinhasDetalhe(void);
static int abaFilme(int r) {   // the movie tab a section belongs to, -1 none
  switch (r) {
    case SEC_ELENCO:       return ABA_ELENCO;
    case SEC_TRAILERS:     return ABA_TRAILERS;
    case SEC_RELACIONADOS: return ABA_RELACIONADOS;
    case SEC_COMENTARIOS:  return ABA_COMENTARIOS;
    case SEC_ESTUDIOS: case SEC_FRASES: case SEC_DETALHES: return ABA_DETALHES;
    default:               return -1;
  }
}
static int foraDaAbaFilme(int r) {
  int a = abaFilme(r);
  return pgAbasFilme() && a >= 0 && abaIdDe(abaInfo) != a;
}
static int ehSecaoDetalhes(int r) {
  return r == SEC_AUD_ARCO || r == SEC_AUD_RADAR || r == SEC_AUD_DIGITAL ||
         r == SEC_TRAILERS || r == SEC_COMENTARIOS || r == SEC_ESTUDIOS ||
         r == SEC_FRASES;
}

// IMDb rating of the open title, 0 when there is none.
static int notaDe(int i) {
  return imdbep_nota_item(cat_item(i));
}
// How many items the Ratings tab has to focus: the seasons, on a series; the
// rating cards, on a movie. It only serves navigation — the drawing already
// knows what to show in each case.
static int nAvaliaveis(void) {
  int i, n = 0;
  if (ehSerie() && extras_n_temporadas() > 0) return extras_n_temporadas();
  for (i = 0; i < EX_NFONTES; i++) {
    int v = extras_nota(i);
    // The catalog fallback also disappears when the source is turned off —
    // "hide IMDb" means hide the card, not just the mdbList rating.
    if (i == EX_IMDB && ajustes_mdblist_fonte(EX_IMDB)) {
      // IMDb's own daily file first (1.6.14), mdbList's copy only without it.
      const CatItem *cx = cat_item(idx);
      int d = cx ? imdbep_nota_titulo(cx->imdb) : 0;
      if (d > 0) v = d; else if (!v) v = notaDe(idx);
    }
    if (v) n++;
  }
  return n;
}

static int abaDisponivel(int id) {
  // MOVIE TABS: a tab is there while its data is there OR still on the way,
  // so the bar does not reshuffle under the remote as answers arrive.
  if (pgAbasFilme()) {
    const CatItem *ci = cat_item(idx);
    switch (id) {
      case ABA_ELENCO:       return 1;
      case ABA_TRAILERS:     return extras_n_trailers() > 0 || extras_carregando();
      case ABA_RELACIONADOS: return extras_n_relacionados() > 0 || extras_carregando();
      case ABA_COMENTARIOS:  return extras_n_comentarios() > 0 || extras_carregando();
      case ABA_DETALHES:     return (ci && ci->imdb[0]) || nLinhasDetalhe() > 0 ||
                                    extras_n_estudios() > 0;
      default:               return 0;
    }
  }
  switch (id) {
    case ABA_ELENCO:       return 1;
    // ONE of the ratings is enough for the tab to be worth it; the card that is
    // missing shows "-", which is what the web does.
    case ABA_AVALIACOES:   return notaDe(idx) > 0 || extras_nota_trakt() > 0;
    case ABA_RELACIONADOS: return extras_n_relacionados() > 0;
    case ABA_COLECAO:      return extras_n_colecao() > 1;
    // No comments tab: in the reference they are a stacked SECTION, and the tabs
    // measured on the TCL are only Direção e Elenco / Avaliações / Recomendações.
    // Leaving both would show the same content in two places.
    case ABA_COMENTARIOS:  return 0;
    case ABA_DETALHES:     return pgAbas();
    case ABA_TRAILERS:     return 0;   // series: trailers live under Details
    default:               return 0;
  }
}
// Translates the visible position `c` to the tab id.
static int abaIdDe(int c) {
  for (int id = 0, v = 0; id < ABA_NFIXAS; id++)
    if (abaDisponivel(id) && v++ == c) return id;
  return ABA_ELENCO;
}
static int nAbasInfo(void) {
  int n = 0;
  for (int id = 0; id < ABA_NFIXAS; id++) if (abaDisponivel(id)) n++;
  return n;
}


static int  secaoN(int r);
static int  secaoColunas(int r);
static int  temporadaEm(int c);
static float larguraTemporada(int c);
static float larguraAbaInfo(int i);

// NULL when unknown — not a fallback list. The fixed lists that used to be here
// existed so the app could run with just a loose folder of images, but the
// price was a REAL title with no loaded name showing up called "Ruptura" or
// "Silo", indistinguishable from real data. Whoever draws omits what comes back
// NULL.
static const char *tituloDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->titulo[0]) ? c->titulo : NULL;
}
static const char *generoDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->genero[0]) ? c->genero : NULL;
}
// Empty when unknown. The fallback list that used to be here stamped
// "2025 · 1 h 54 min" on a title whose metadata had not yet arrived — INVENTED
// year and duration, in the hero's meta line, next to real data. partirMeta
// already handles an empty string and returns the two empty fields; whoever
// draws omits each of them.
static const char *fichaDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->meta[0]) ? c->meta : "";
}
static const char *sinopseDe(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->sinopse[0]) ? c->sinopse : NULL;
}
// THE ART THE DETAIL OPENED WITH IS THE ART UNTIL IT CLOSES.
//
// Owner's request (19/09): "a arte ta boa quando abre o filme, nao tem
// necessidade nenhuma de trocar; alem de ficar feio tudo atualizando o tempo
// todo". What was swapping: discovery enriches the OPEN title on a thread (TMDB
// id, localized title, logo in the configured language, w1280 backdrop) and
// writes it into the CatItem — and the detail, reading cat_item() every frame,
// redrew with the new logo a few seconds after opening, and with a new
// background when the catalog brought only the poster. From the couch that is
// the art "reloading".
//
// Freeze: on open, the url of the background and the logo is saved; while open,
// those are used. The enrichment keeps happening and stays in the catalog —
// the next opening, and the home, already see the localized logo. With no logo
// at all on open, whatever arrives gets in (empty is not "good art").
static char arteFixa[512], logoFixo[512], logoCatalogoFixo[512];
static int  arteFixaPoster;

static const char *logoDe(int i) {
  const CatItem *c = cat_item(i);
  if (i == idx && logoFixo[0]) return logoFixo;
  if (i == idx) {
    const char *u = artehero_logo_sessao(c);
    if (u) {
      snprintf(logoFixo, sizeof logoFixo, "%s", u);
      if (c && c->logo[0])
        snprintf(logoCatalogoFixo, sizeof logoCatalogoFixo, "%s", c->logo);
    }
    return u;
  }
  // THE CATALOG KEEPS THE LOGO AT `original`, which on TMDB is 4127 px wide for
  // a drawing of at most 1000 (NV_DETW_LOGO_MAXW). Same as the background: the
  // one who knows the size of the drawing is the one who draws, so the policy
  // stays in artehero.c and the catalog url does not change.
  if (c && c->logo[0]) return artehero_url_logo(c->logo);
  return NULL;
}
static const char *arteDeViva(int i);
static const char *arteDe(int i) {
  // "TROCAR ARTE" OPEN (#142): the page shows the already-loaded preview of the
  // focused thumbnail — it is what makes Cor viva and the veil follow the
  // choice before OK, with no path of its own.
  if (i == idx) { const char *pv = trocaarte_previa_fundo(); if (pv) return pv; }
  // Frozen, BUT NOT STUCK ON A 404: the chosen source's url may be virtual
  // (TMDB/Trakt by id, artereserva.h) and only after the download is it known
  // whether it exists. If it failed, release it and choose again (falls to the
  // next one).
  if (i == idx && arteFixa[0] && !tex_falhou(arteFixa)) return arteFixa;
  { const char *u = arteDeViva(i);
    if (i == idx && u) snprintf(arteFixa, sizeof arteFixa, "%s", u);
    return u; }
}
static const char *arteDeViva(int i) {
  const CatItem *c = cat_item(i);
  // A detail must never inherit the art of another catalog position. When the
  // title's own backdrop is missing, the renderer shows the neutral state and
  // preserves the layout, awaiting a possible enrichment of the same item.
  // FULL SCREEN ASKS FOR THE LARGE ART. The backdrop stored in the catalog was
  // sized for the CARD (the TMDB path comes in as w1280); drawing that at 1920
  // enlarges it 1.5x. artehero_url steps up to the large version of the same
  // art and, when there is no background at all and the title has an IMDb id,
  // builds the metahub url — which is a real background instead of the
  // stretched poster.
  // THE SOURCE IS THE HIGHLIGHT'S RULE (artehero_url_destaque): with "Destaque
  // com outra arte" off it is the card's photo; on, the same one the home's
  // highlight showed — opening the title does not change the photo in either.
  if (c && (c->backdrop[0] || c->imdb[0])) {
    const char *grande = artehero_url_destaque(c, ajustes_hero_fonte(),
                                               ajustes_hero_arte_diferente());
    if (grande) return grande;
  }
  // The title's own poster is the safe fallback. The drawing treats it as
  // contained art, not as a 16:9 cover, to preserve faces, lettering and
  // proportion.
  if (c && c->poster[0]) return c->poster;
  return NULL;
}

static int arteDetalheEhPoster(int i) {
  const CatItem *c = cat_item(i);
  // Frozen together with the art: the response describes the stored url, not
  // what the enrichment may have put in the catalog afterwards.
  if (i == idx && trocaarte_previa_fundo()) return 0;   // previa: sempre fundo
  if (i == idx && arteFixa[0]) return arteFixaPoster;
  { int r = c && !c->backdrop[0] && c->poster[0];
    if (i == idx) arteFixaPoster = r;
    return r; }
}

static void desenhaArteDetalhe(GfxRect alvo, GLuint tex, const char *arte,
                               int poster, float alpha, float pg) {
  if (!tex) {
    gfx_cor(alvo, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, alpha);
    return;
  }
  gfx_tex_aspect_atual = tex_aspecto(arte);
  if (!poster) {
    // uFoco = vignette strength: falls with the scroll (pg) and with the
    // "Escurecimento do fundo" setting (0 = clean art).
    float veu = (1.0f - pg) * ajustes_detalhe_veu();
    // TRAILER PLAYING BEHIND THE CANVAS: opens the hole, the art fades out over
    // it (trailerFade) and the vignette stays as a veil with alpha, so the text
    // keeps resting on the same darkness. Fallback poster does not enter here:
    // the hole is the whole area, and the contained poster does not cover it.
    if (trailerFade > 0.005f && trailer_aberto() && !trailer_cheia()) {
      gfx_furo(alvo);
      if (trailerFade < 0.995f)
        gfx_rect(alvo, tex, GFX_DETALHE, veu, 0, 0, 0.0f, 0, 0, 0, alpha * (1.0f - trailerFade));
      // In cinema mode the text block left: the veil leaves with it (stays at 15%,
      // so the small corner logo does not float over a bright scene).
      gfx_rect(alvo, 0, GFX_DETALHE, veu * (1.0f - 0.85f * anim_suave(trailerCopy)), 1.0f, 0, 0.0f, 0, 0, 0, alpha * trailerFade);
    } else
      gfx_rect(alvo, tex, GFX_DETALHE, veu, 0, 0, 0.0f, 0, 0, 0, alpha);
  } else {
    float ap = gfx_tex_aspect_atual > 0.05f ? gfx_tex_aspect_atual : (2.0f / 3.0f);
    float h = alvo.h * 0.90f, w = h * ap, maxW = alvo.w * 0.42f;
    if (w > maxW) { w = maxW; h = w / ap; }
    GfxRect r = { alvo.x + alvo.w - w - 72.0f,
                  alvo.y + (alvo.h - h) * 0.5f, w, h };
    gfx_rect(r, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_atual = 0.0f;
}
static int ehSerie(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  if (ci->tipo[0]) return strcmp(ci->tipo, "series") == 0;
  return cat_n_episodios(idx) > 0;
}

static float suave(float x) {
  x = anim_clamp(x, 0.0f, 1.0f);
  return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
}
static float fase2(void) { return suave((t - 0.45f) / 0.55f); }

// The embedded Inter only has Regular, Medium and Bold, and the page asks for
// 500, 600 and 800 at sizes (32, 26, 21) that only exist in Regular in text.c's
// table — which is another agent's file in this session. Thickening by
// redrawing the same line with sub-pixel offsets is what is left, and it is
// what rasterizers call "faux bold": it costs a single texture, because the
// line comes from the cache.
static void txt_peso(TxtLinha l, float x, float y, float a, float grossura) {
  txt_desenhar_alpha(l, x, y, a);
  if (grossura > 0.05f) txt_desenhar_alpha(l, x + grossura * 0.5f, y, a);
  if (grossura > 0.9f)  txt_desenhar_alpha(l, x + grossura, y, a);
}

void detail_abrir(const HomeItem *it) {
  sorteioT = sorteioE = 0;
  pediuMenu = 0;
  marco("detail_abrir");
  // THE PREVIOUS TITLE MAY HAVE LEFT A THREAD IN FLIGHT. Switching title from
  // inside (an actor credit, a "Mais como este") reopens this screen without
  // going through the closing, and without this the old series' requests kept
  // going out to a page nobody is looking at anymore. The two modules stop at
  // the next episode boundary and discard the rest; serieaud_abrir/
  // seriefrases_abrir clear the mark by themselves.
  serieaud_fechar();
  seriefrases_fechar();
  trocaarte_fechar();
  audAberta = 0; audTempAberta = -1; audTempVista = -1; frasesAberta = 0;
  item = *it;
  aberto = 1; saindo = 0; nivel = 0; botao = 0;
  t = 0.0f; pg = 0.0f; scrollY = 0.0f; velY = 0.0f; abaInfo = 0; pessoaAberta = 0;
  for (int k = 0; k < 16; k++) linhaFocoA[k] = 1.0f;
  relFoco = 0; pedAbrir = -1; ratTemp = 0; ratSinc = 0;
  trailer_fechar(); trailerDesde = 0; trailerTentado = 0; trailerFade = 0.0f;
  trailerEtapa = 0; trailerPrazo = 0;
  trailerSemFonteLogado = 0;
  botaoTrailerPedido = 0; semTrailerAte = 0; semTrailerPorque[0] = 0; ytLancadoEm = 0;
  trailerCopy = 0.0f; trailerCopyOculta = 0;
  idx = it->indice;
  // Collections and grids open the detail directly, without going through
  // abrirTitulo in app.c. The alias must exist before the extras and episode
  // requests.
  { const CatItem *ci = cat_item(idx);
    if (ci) {
      CatItem edit = *ci;
      if (seriealias_aplicar(&edit)) cat_atualizar_item(idx, &edit);
    } }
  revistaVista = cat_revisao();
  // Saves identity and copy BEFORE any republishing. See revalidarIdx.
  arteFixa[0] = logoFixo[0] = logoCatalogoFixo[0] = 0;
  arteFixaPoster = 0;   // arte nova por abertura
  { const CatItem *ci0 = cat_item(idx);
    idxImdb[0] = 0; idxTemCopia = 0;
    if (ci0) {
      snprintf(idxImdb, sizeof idxImdb, "%s", ci0->imdb);
      idxCopia = *ci0; idxTemCopia = 1;
    } }
  { const CatItem *ci0 = cat_item(idx);
    artehero_logo_sessao_iniciar(ci0); }
  // Trakt rating, comments and related. Requested at OPENING and not in the
  // drawing: the tabs only appear after the data arrives, and requesting in the
  // drawing would make the tab bar pop up with the title already on screen.
  //
  // NO `if (imdb[0])`: a title with no id also goes through extras_pedir, which
  // is what zeroes what the previous title published (issue #60, see extras.c).
  { const CatItem *ci = cat_item(idx);
    extrasSerie = ehSerie();
    extras_pedir(cat_id_fonte(ci), extrasSerie,
                 ci && !ci->imdbFonte[0] ? ci->tmdb : 0);
    // Requesting now is what leaves the trailer ready when the page settles.
    // Apple on both targets; IMDb on LG and, on Samsung, only through the
    // recommendations service (the API requires a Referer, which the browser
    // does not let you set, and its CORS only accepts imdb.com — #136).
    if (trailer_suportado() && ci && ci->imdb[0]) {
      trailerapple_pedir(ci->imdb, ci->titulo, ci->meta, ehSerie());
      if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) trailerimdb_pedir_tipo(ci->imdb, ehSerie());
    }
  }
  // The marked tab must be the one of the "Continuar assistindo" season, not
  // that of the series' first episode. Issue #43: opening through the row with
  // S2E2 in progress the tab always lit up "Temporada 1" (the first episode
  // loaded) — and the owner, going down to the episode row, saw the column
  // ZEROED by irParaTemporada (comment there: "trocar de aba REINICIA a
  // fileira"), which pushed the focus back to the season on display — which,
  // since the tab had been the wrong one, was 1, and he read that as
  // "voltou para T1E1". The root is the same in both: nothing here asked about
  // progress.
  //
  // Same priority as the "Retomar" button (see episodioAlvo, served in
  // episodioPadrao): the local progress in CatItem, which already arrives with
  // the title — without depending on /shows/<id>/progress/watched, which has
  // not responded yet at this instant.
  temporada = 0;
  epAncora = 0;
  comEpT = comEpE = 0;
  { const CatItem *ci0 = cat_item(idx);
    int t = 0, e = 0, achou = 0;
    if (ci0 && ci0->progresso > 0 && ci0->progresso < 90 &&
        ci0->temporada > 0 && ci0->episodio > 0) {
      t = seriealias_monster_card_temporada(ci0) ? 1 : ci0->temporada;
      e = ci0->episodio; achou = 1;
    } else {
      const CatEp *e0 = cat_episodio(idx, 0);
      if (e0) { t = e0->temporada; e = e0->episodio; achou = 1; }
    }
    if (achou && ci0) {
      int k, n = cat_n_episodios(idx), i, col = 0, achouCol = -1;
      for (k = 0; k < ci0->nTemporadas; k++)
        if (ci0->temporadas[k] == t) { temporada = k; break; }
      for (i = 0; i < n; i++) {
        const CatEp *ep = cat_episodio(idx, i);
        if (!ep || ep->temporada != t) continue;
        if (ep->episodio == e) { achouCol = col; break; }
        col++;
      }
      if (achouCol >= 0) epAncora = achouCol;
    }
    if (ci0 && ci0->temporadaFonte > 0 &&
        !seriealias_monster_card_temporada(ci0) &&
        !(ci0->progresso > 0 && ci0->progresso < 90)) {
      temporada = ci0->temporadaFonte - 1;
      for (int k = 0; k < ci0->nTemporadas; k++)
        if (ci0->temporadas[k] == ci0->temporadaFonte) { temporada = k; break; }
      epAncora = 0;
    } }
  int cols[N_SECOES]; for (int i = 0; i < N_SECOES; i++) cols[i] = secaoColunas(i);
  focus_iniciar(&foco, N_SECOES, cols);
  // WITHOUT THIS, going down from the hero (foco.coluna = 0, row further down)
  // and switching tabs (irParaTemporada) rewrite the two values above with zero
  // before the user touches anything — colunaLembrada is the MEMORY that
  // focus_mover consults when entering a row (focus.c:26), and it is born zeroed
  // by focus_iniciar's memset. Seeding it here is the only way for the page to
  // remember where the progress was.
  foco.colunaLembrada[SEC_TEMPORADAS] = temporada;
  foco.colunaLembrada[SEC_EPISODIOS]  = epAncora;
  ancoraManual = ancoraT = ancoraE = 0; ancoraRev = prog_revisao();
  memset(animFoco, 0, sizeof animFoco);
  memset(scrollSec, 0, sizeof scrollSec); memset(velSec, 0, sizeof velSec);
  memset(revEp, 0, sizeof revEp); memset(revRel, 0, sizeof revRel);
}

int detail_aberto(void) { return aberto; }

// 0..1 of how much the detail has already taken over the screen. The home reads
// this to LOWER the rows while it comes in: it is the movement the owner
// describes as "so os posters descem". It stays here and not in a shared
// variable because the spring that produces it is the same as the drawing's —
// two different clocks would mismatch.
float detail_progresso(void) { return aberto ? suave(t) : 0.0f; }

// Season and episode IN FOCUS, for whoever is going to request a source.
//
// Without this addons_buscar received only the series' imdb and pinned ":1:1" —
// and that is why the sources were always those of episode 1, whichever was
// chosen. Returns 0 when the focus is not on the episode row; in that case the
// caller falls back to the first episode of the season on display, which is
// what the screen shows above.
// WHERE THE OWNER STOPPED, or where he should start.
//
// Three sources, in this order:
//   1. the episode IN FOCUS, when it is on the episode row — there the choice
//      is explicit and beats any history;
//   2. the episode IN PROGRESS (Trakt progress in the CatItem itself), which is
//      the "Retomar";
//   3. the FIRST UNWATCHED, sweeping the seasons in order with the
//      /shows/<id>/progress/watched that extras.c already reads — the
//      "Proximo".
//
// The comment that existed here said the native catalog "nao guarda quais
// episodios ja foram vistos". It really does not, but extras_ep_visto() has
// known since the per-episode rating panel was built — the claim went stale
// and the button kept pointing at T1E1 on a series already started, which is
// what the owner reported.
//
// THE NEWEST LOCAL RECORD OF THIS SERIES (progresso.c), cached by the
// progress revision because episodioAlvo runs every frame for the label.
static int progLocalDaSerie(const CatItem *ci, ProgRegistro *out) {
  static char id[64]; static unsigned rev; static int perfil, tem;
  static ProgRegistro r;
  char agora[64];
  if (!ci || !ci->imdb[0]) return 0;
  prog_content_id(agora, sizeof agora, ci->imdb, NULL, NULL);
  if (!agora[0]) return 0;
  unsigned v = prog_revisao();
  if (strcmp(agora, id) || v != rev || perfil != perfis_ativo() || !id[0]) {
    snprintf(id, sizeof id, "%s", agora); rev = v; perfil = perfis_ativo(); tem = 0;
    ProgRegistro *rs = calloc(PROG_MAX, sizeof *rs);
    if (rs) {
      int n = prog_ler(rs, PROG_MAX);   // newest first
      for (int i = 0; i < n; i++)
        if (!strcmp(rs[i].contentId, id)) { r = rs[i]; tem = 1; break; }
      free(rs);
    }
  }
  if (tem && out) *out = r;
  return tem;
}

// The episode after S<t>E<e> in the episode list (specials left out), or 0.
// In order, not "first unwatched": on a rewatch every episode is already
// watched, and finishing S5E22 still means S5E23 is next.
static int episodioSeguinte(int t, int e, int *ot, int *oe) {
  int bt = 0, be = 0;
  for (int i = 0; i < cat_n_episodios(idx); i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (!ep || ep->temporada < 1 || ep->episodio < 1) continue;
    if (ep->temporada < t || (ep->temporada == t && ep->episodio <= e)) continue;
    if (!bt || ep->temporada < bt || (ep->temporada == bt && ep->episodio < be)) {
      bt = ep->temporada; be = ep->episodio;
    }
  }
  if (!bt) return 0;
  *ot = bt; *oe = be;
  return 1;
}

// `origem` (optional) returns 1 = focus, 2 = resume, 3 = next, 0 = first.
static int episodioAlvo(int *temp, int *epis, int *origem) {
  const CatItem *ci = cat_item(idx);
  const CatEp *ep = NULL;
  if (origem) *origem = 0;

  if (foco.fileira == SEC_EPISODIOS) ep = cat_episodio(idx, epAbsoluto(foco.coluna));
  if (ep) {
    if (temp) *temp = ep->temporada;
    if (epis) *epis = ep->episodio;
    if (origem) *origem = 1;
    return 1;
  }
  // WHAT WAS JUST WATCHED ON THIS TV. The page's item may be a Continue
  // watching card, which the local progress never rewrites, and Trakt's
  // progress was read when the page opened: after finishing S5E22 both still
  // said S5E22 (Roro, 1.5.69). A local record at least as new as the item
  // wins: finished = the next episode, in progress = resume it.
  { ProgRegistro r;
    if (progLocalDaSerie(ci, &r) && r.temporada > 0 && r.episodio > 0 &&
        r.lastWatchedMs >= ci->retomadoMs) {
      int t, e;
      if (prog_concluido(&r) && episodioSeguinte(r.temporada, r.episodio, &t, &e)) {
        if (temp) *temp = t;
        if (epis) *epis = e;
        if (origem) *origem = 3;
        return 1;
      }
      if (prog_andamento(&r)) {
        if (temp) *temp = r.temporada;
        if (epis) *epis = r.episodio;
        if (origem) *origem = 2;
        return 1;
      }
    } }
  // In progress: the "Continuar assistindo" item carries season and episode.
  if (ci && ci->progresso > 0 && ci->progresso < 90 && ci->temporada > 0 && ci->episodio > 0 &&
      !extras_ep_visto(ci->temporada, ci->episodio)) {
    if (temp) *temp = ci->temporada;
    if (epis) *epis = ci->episodio;
    if (origem) *origem = 2;
    return 1;
  }
  // An arc card opens that arc's season, even if the main series' progress
  // has not yet arrived from Trakt.
  if (ci && ci->temporadaFonte > 0) {
    int temporadaDoCard = seriealias_monster_card_temporada(ci) ? 1 : ci->temporadaFonte;
    const CatEp *primeiro = NULL;
    for (int i = 0; i < cat_n_episodios(idx); i++) {
      const CatEp *candidato = cat_episodio(idx, i);
      if (!candidato || candidato->temporada != temporadaDoCard) continue;
      if (!primeiro) primeiro = candidato;
      if (!extras_ep_visto(candidato->temporada, candidato->episodio)) {
        if (temp) *temp = candidato->temporada;
        if (epis) *epis = candidato->episodio;
        return 1;
      }
    }
    if (primeiro) {
      if (temp) *temp = primeiro->temporada;
      if (epis) *epis = primeiro->episodio;
      return 1;
    }
    if (temp) *temp = temporadaDoCard;
    if (epis) *epis = 1;
    return 1;
  }
  // A Continue watching "up next" card names the next episode itself, already
  // in the addon's numbering (Trakt's own next_episode below may be in
  // Trakt's numbering for anime).
  if (ci && ci->continuarSeguinte && ci->temporada > 0 && ci->episodio > 0) {
    if (temp) *temp = ci->temporada;
    if (epis) *epis = ci->episodio;
    if (origem) *origem = 3;
    return 1;
  }
  // First unwatched. Only holds when Trakt has already responded; with no data
  // at all extras_n_temporadas() is 0 and it falls on the first episode, as
  // before.
  { int t, e;
    if (extras_proximo_episodio(&t, &e)) {
      if (temp) *temp = t;
      if (epis) *epis = e;
      if (origem) *origem = 3;
      return 1;
    }
  }
  { int t, i, nt = extras_progresso_pronto() ? extras_n_temporadas() : 0;
    for (t = 0; t < nt; t++) {
      int tn = extras_temporada_numero(t), ne = extras_n_eps(t);
      for (i = 0; i < ne; i++) {
        int en = extras_ep_numero(t, i);
        if (en > 0 && !extras_ep_visto(tn, en)) {
          if (temp) *temp = tn;
          if (epis) *epis = en;
          if (origem) *origem = 3;
          return 1;
        }
      }
    } }
  // THE FIRST OF THE SEASON ON DISPLAY, which is what the note above promises —
  // with the joined list this was the first episode of the SERIES, whichever
  // tab was open.
  ep = cat_episodio(idx, epAbsoluto(0));
  if (!ep) return 0;
  if (temp) *temp = ep->temporada;
  if (epis) *epis = ep->episodio;
  return 1;
}

// Episode the COMMENTS follow: the last one the focus stepped on; before the
// focus goes through the row, the same target as the play button.
static int episodioDosComentarios(int *temp, int *epis) {
  if (foco.fileira != SEC_EPISODIOS && comEpT > 0 && comEpE > 0) {
    *temp = comEpT; *epis = comEpE; return 1;
  }
  return episodioAlvo(temp, epis, NULL);
}

// THE SEASON TABS AND THE EPISODE ROW OPEN ON THE EPISODE THE BUTTON NAMES.
// The opening only knew the item's own in-progress episode; an "up next" card,
// a finished episode or Trakt's next episode (which arrives later) left the
// row on S1E1 (Roro, 1.5.69). Re-anchors whenever the target changes, until
// the person walks into the tabs or the row themselves; finishing an episode
// here (new local progress) lets it follow again.
static void ancorarNoAlvo(void) {
  const CatItem *ci = cat_item(idx);
  int t = 0, e = 0, de = 0;
  if (!ci || !ehSerie() || ci->nTemporadas < 1) return;
  if (nivel >= 1 && (foco.fileira == SEC_TEMPORADAS || foco.fileira == SEC_EPISODIOS)) { ancoraManual = 1; return; }
  { unsigned v = prog_revisao();
    if (v != ancoraRev) { ancoraRev = v; ancoraManual = 0; ancoraT = ancoraE = 0; comEpT = comEpE = 0; } }
  if (ancoraManual || comEpT > 0) return;
  if (!episodioAlvo(&t, &e, &de) || de < 2 || t < 1 || e < 1) return;
  if (t == ancoraT && e == ancoraE) return;
  int k, aba = -1, col = 0, achou = -1;
  for (k = 0; k < ci->nTemporadas; k++) if (ci->temporadas[k] == t) { aba = k; break; }
  if (aba < 0) return;
  for (int i = 0; i < cat_n_episodios(idx); i++) {
    const CatEp *ep = cat_episodio(idx, i);
    if (!ep || ep->temporada != t) continue;
    if (ep->episodio == e) { achou = col; break; }
    col++;
  }
  if (achou < 0) return;   // that season's episodes are not here yet
  ancoraT = t; ancoraE = e;
  temporada = aba; epAncora = achou;
  foco.colunaLembrada[SEC_TEMPORADAS] = aba;
  foco.colunaLembrada[SEC_EPISODIOS] = achou;
}

int detail_ep_foco(int *temp, int *epis) {
  if (!aberto) return 0;
  // The shuffle pick holds for the play request it armed: several app.c
  // paths ask in the same flow (source id, subtitles, player). The next key on
  // this page drops it (detail_evento).
  if (sorteioT > 0 && sorteioE > 0) {
    *temp = sorteioT; *epis = sorteioE;
    return 1;
  }
  return episodioAlvo(temp, epis, NULL);
}

int detail_assentado(void) {
  return aberto && !saindo && t > 0.985f && nivel == 0;
}

// Backdrop rectangle IN THIS frame and the opacity it comes out with. One
// calculation, used by detail_cobre_tela and by detail_desenhar — if the two
// diverge, the home disappears a frame before the art covers and the screen
// flickers.
static void backdropRect(GfxRect *r, float *opac) {
  float s = suave(t);
  GfxRect de;
  home_hero_rect(&de.x, &de.y, &de.w, &de.h);
  r->x = de.x + (0.0f - de.x) * s;
  r->y = de.y + (0.0f - de.y) * s;
  r->w = de.w + (NV_TELA_W - de.w) * s;
  r->h = de.h + (NV_TELA_H - de.h) * s;
  // Rises FAST (s*3, not s): the art underneath is the same, so the ramp only
  // swaps the hero's vignette for the detail's.
  *opac = anim_clamp(s * 3.0f, 0.0f, 1.0f);
}

int detail_cobre_tela(void) {
  // The backdrop is FULL-BLEED: as soon as it finishes growing, not a pixel of
  // the previous screen is left. Drawing the home underneath cost a whole frame
  // of fill for nothing — measured at 42 ms in the worst frame.
  //
  // THE CONDITION WAS `suave(t) > 0.995`, which is only true at t > 0.83: the
  // home kept being drawn for 83% of the opening, and that window is where the
  // jank measured on the device was (clr=38.3ms with an idle CPU — GPU drowned
  // in fill, home + flat background + backdrop, three full-screen layers or
  // more).
  //
  // Now the question is the right one: has the backdrop rectangle already
  // reached the four edges AND is it already opaque? With the hero full screen
  // it is born practically the size of the screen, so the answer comes at
  // t ~ 0.13 — the home leaves six times earlier. When the origin does NOT
  // cover (hero as a strip, or the detail opened from search), the calculation
  // answers `no` and the home keeps being drawn: that is why this is a coverage
  // measure and not a new threshold on `t`.
  if (!aberto) return 0;
  { GfxRect r; float opac;
    backdropRect(&r, &opac);
    if (opac < 0.999f) return 0;
    return r.x <= 0.5f && r.y <= 0.5f &&
           r.x + r.w >= NV_TELA_W - 0.5f && r.y + r.h >= NV_TELA_H - 0.5f;
  }
}

// --- "Detalhes do Filme" table ----------------------------------------------
//
// One row per field WITH A VALUE. An empty field does not become a row with a
// dash: it disappears. This is the same rule desenhaAvaliacoes already uses for
// a source with no rating, and it is what stops the table from becoming a
// half-filled form when TMDB does not have the data.
typedef struct { const char *chave; char valor[168]; } LinhaDet;

// "111" -> "1h 51m"; "47" -> "47min". O TMDB manda minutos crus.
static void duracaoTexto(int min, char *dst, size_t tam) {
  if (min <= 0) { dst[0] = 0; return; }
  if (min < 60) { snprintf(dst, tam, "%dmin", min); return; }
  if (min % 60) snprintf(dst, tam, "%dh %dmin", min / 60, min % 60);
  else          snprintf(dst, tam, "%dh", min / 60);
}

static int montarDetalhes(LinhaDet *o, int max) {
  int n = 0;
  const CatItem *ci = cat_item(idx);
  const char *v;

  #define DET_POE(K, S) do {                                   \
    if ((n) < (max) && (S) && (S)[0]) {                        \
      o[n].chave = (K);                                        \
      snprintf(o[n].valor, sizeof o[n].valor, "%s", (S));      \
      n++;                                                     \
    } } while (0)

  DET_POE("Status", extras_ficha_status());
  { char dt[48]; desc_data_extenso(extras_ficha_lancamento(), dt, sizeof dt);
    DET_POE("Lançamento", dt); }
  { char d[32]; duracaoTexto(extras_ficha_duracao(), d, sizeof d);
    DET_POE("Duração", d); }
  // Rating: the one from the TMDB sheet is the good one. The catalog's serves as
  // a fallback, and since the hard-coded "14" left descoberta.c it only has a
  // value when it came from the catalog file, which is real data.
  v = extras_ficha_classificacao();
  if (!v || !v[0]) v = (ci && ci->classificacao[0]) ? ci->classificacao : NULL;
  DET_POE("Classificação", v);
  // Country: the full TMDB list when there is one; otherwise the single one that
  // Cinemeta gives.
  v = extras_ficha_paises();
  if (!v || !v[0]) v = (ci && ci->pais[0]) ? ci->pais : NULL;
  DET_POE("País de Origem", v);
  DET_POE("Direção", (ci && ci->direcao[0]) ? ci->direcao : NULL);

  #undef DET_POE
  return n;
}

static int nLinhasDetalhe(void) {
  LinhaDet l[NV_DETF_DET_MAXL];
  return montarDetalhes(l, NV_DETF_DET_MAXL);
}

// Height of a section's CONTENT (without the header). Serves the movie's
// stacking and the culling. Before, each of these numbers lived hard-coded in
// the middle of the drawing, and a new section silently inherited the cast's
// height.
static float alturaSecao(int r) {
  switch (r) {
    case SEC_TEMPORADAS: return NV_DETP_TEMP_H;
    case SEC_EPISODIOS:  return epH();
    case SEC_ABAS_INFO:  return NV_DETP_ABA_H;
    case SEC_ELENCO:     return NV_DETF_EL_ALT;
    case SEC_TRAILERS:     return NV_DETF_TR_ALT;
    case SEC_RELACIONADOS: return 318.0f + 46.0f;   // cartaz + titulo/ano
    // + the header: without it the next section ("Detalhes do Filme") was
    // stacked using only the cards' height and came out ON TOP of them.
    case SEC_COMENTARIOS:  return alturaCabComentarios() + COM_CARD_H;
    // On the series the "Redes e estudios" title comes out INSIDE the section
    // (cabecalhoDe returns NULL for it), so the title line enters the height.
    case SEC_ESTUDIOS:     return EST_CARD_H + (ehSerie() ? EST_TITULO_H : 0.0f);
    case SEC_DETALHES:     return nLinhasDetalhe() * NV_DETF_DET_LINHA;
    // The two on-demand ones: the HEADER while nobody has entered (title +
    // provenance + cost, three lines) and the height MEASURED on the last draw
    // after that.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL: {
      int b = r - SEC_AUD_ARCO;
      if (!audAberta) return CHAMADA_H;
      return audAlt[b] > AUD_PISO[b] ? audAlt[b] : AUD_PISO[b];
    }
    case SEC_FRASES:    return frasesAberta ? frasesAlt : CHAMADA_H;
  }
  return 0.0f;
}

static int secaoN(int r) {
  const CatItem *ci = cat_item(idx);
  if (pgAbas() && ehSecaoDetalhes(r) && abaIdDe(abaInfo) != ABA_DETALHES) return 0;
  if (foraDaAbaFilme(r)) return 0;
  switch (r) {
    case SEC_TEMPORADAS:
      // A movie has no season: the row DISAPPEARS instead of showing tabs that
      // lead nowhere. It is what the web does — `.series-season-row` only
      // exists in the series layout.
      if (!ehSerie()) return 0;
      if (ci && ci->nTemporadas > 0)
        return ci->nTemporadas < N_ITENS ? ci->nTemporadas : N_ITENS;
      return 0;
    case SEC_EPISODIOS: {
      int q = epVisiveis();
      if (q <= 0) return 0;
      return q < N_ITENS ? q : N_ITENS;
    }
    // A single tab = hidden bar, like the web's `tabItems.length > 1`.
    // MOVIES HAVE NO TABS: the movie page stacks the sections with their own
    // header, so the tab bar does not enter. Without this guard the movie ended
    // up with both things at once — the bar AND the headers.
    case SEC_ABAS_INFO: {
      int n;
      if (!ehSerie() && !pgAbasFilme()) return 0;
      n = nAbasInfo();
      return n > 1 ? n : 0;
    }
    // THE BOTTOM ROW IS THE CHOSEN TAB, not "the cast". This slot draws the
    // cast, the "Mais como este" posters, the rating cards, the collection or
    // the comments — desenhaSecao swaps the content in place. If the count kept
    // being only the cast's, choosing another tab left the row with the wrong
    // number of columns, and a guard in the event BLOCKED going down to it
    // altogether: you could move the tabs and nothing else.
    //
    // With no cast the section does not exist — there is no reserve. The
    // `N_ELENCO` that used to sit here as a default filled the row with six
    // demo names even on a title the app does not know who stars in.
    case SEC_ELENCO: {
      int n;
      if (pgAbasFilme()) {   // the movie's Cast tab is only the cast
        n = (ci && ci->nElenco > 0) ? ci->nElenco : 0;
        return n < NV_DETF_EL_MAX ? n : NV_DETF_EL_MAX;
      }
      switch (abaIdDe(abaInfo)) {
        case ABA_AVALIACOES:   n = nAvaliaveis();           break;
        case ABA_RELACIONADOS: n = extras_n_relacionados(); break;
        case ABA_COLECAO:      n = extras_n_colecao();      break;
        // The comment card is not chosen one by one; what RECEIVES focus is
        // the two pills of the "Série | Episódio" selector. A movie has no
        // episode: a single column is left, so the focus can land on the row and
        // the page scroll to the cards.
        case ABA_COMENTARIOS:  n = ehSerie() ? 2 : 1; break;
        // Details has no row of its own: its sections stack below the bar.
        case ABA_DETALHES:     n = 0; break;
        default:               n = (ci && ci->nElenco > 0) ? ci->nElenco : 0;
      }
      return n < NV_DETF_EL_MAX ? n : NV_DETF_EL_MAX;
    }
    // Recommendations and Details only exist on a MOVIE — on the series the same
    // content lives behind the TABS. Trailers exist on both (#123).
    //
    // These last two were exactly what was lost when the tabs were taken off
    // the movie: the data was always there (the log shows "coment=8 rel=12"),
    // but with no tab and no section there was no way to reach it.
    case SEC_TRAILERS:
      return extras_n_trailers();
    case SEC_RELACIONADOS: {
      int n;
      if (ehSerie()) return 0;
      n = extras_n_relacionados();
      return n < N_ITENS ? n : N_ITENS;
    }
    // A comment is not chosen one by one: ONE column, just so the focus lands and
    // the page scrolls to the cards.
    // COMMENTS EXIST ON BOTH. In the reference the Trakt section is STACKED
    // below the cast row on the series too — it is not a tab. Here it only
    // existed on movies, and on the series it lived behind a tab the reference
    // does not have; the owner saw this as "falta a secao do trakt na de
    // series".
    //
    // Columns: the two pills of the "Série | Episódio" selector on the series;
    // on a movie there is no episode, so a single column is left for the focus
    // to land on.
    case SEC_COMENTARIOS: {
      int nc = nCartoesCom();
      if (nc <= 0 && extras_n_comentarios() <= 0) return 0;
      return nPilulasCom() + nc;
    }
    // Production companies (movie) and networks+companies (series) coming from
    // TMDB. Each logo is a focusable column that opens the entity's browse — the
    // same path as the synthetic TMDB folders of the collections.
    case SEC_ESTUDIOS: {
      int n = extras_n_estudios();
      return n < N_ITENS ? n : N_ITENS;
    }
    // The table is ONE focusable column, not one per row: the D-pad goes down to
    // it, it scrolls onto the screen and that is it. Zero columns would make
    // focus_mover SKIP it (focus.c:25) and the section would become unreachable
    // — hence also unscrollable.
    case SEC_DETALHES:
      if (ehSerie()) return 0;
      return nLinhasDetalhe() > 0 ? 1 : 0;
    // ONE COLUMN PER EPISODE of the chosen season: it is the selector of the
    // fingerprint panel, which highlights one episode at a time
    // (serieaud_selecionar). The count comes from extras.h and not from the
    // audience module — it has to exist BEFORE the first request, otherwise the
    // section would have zero columns, focus_mover would skip over it (focus.c)
    // and the request could never be fired: the section would be unreachable
    // forever because it depends on itself.
    //
    // Without this list the section DOES NOT EXIST, and it is the same
    // condition as "no Trakt": the per-episode ratings and the episode numbers
    // all come from `seasons?extended=episodes,full`. There is no section
    // offered here that cannot work on this installation.
    // THE FIRST BAND IS THE DOOR. It exists as soon as there is an episode list
    // — it is through it that the focus enters and the request goes out. The
    // other two only gain a column AFTER that: while nobody has entered, they
    // have nothing to draw, and a row that receives focus without drawing
    // anything is exactly what this file already avoids in three other places.
    //
    // The ARC and the RADAR are ONE column: the focus lands, the page scrolls to
    // the chart and that is it. The one with a column PER EPISODE is the
    // fingerprint, where the choice changes the footer of raw numbers
    // (serieaud_selecionar).
    case SEC_AUD_ARCO:
      return audTemp() >= 0 ? 1 : 0;
    case SEC_AUD_RADAR:
      return (audAberta && audTemp() >= 0) ? 1 : 0;
    case SEC_AUD_DIGITAL: {
      int t = audTemp(), n;
      if (!audAberta || t < 0) return 0;
      n = extras_n_eps(t);
      return n < N_ITENS ? n : N_ITENS;
    }
    // ONE COLUMN ONLY, always, for two reasons that pull the same way:
    //
    //   the quotes are a VERTICAL list (like the "Coleção" tab), so what moves
    //   between them is up/down handled in detail_evento, not the column; and
    //
    //   the count CANNOT depend on seriefrases_n(). It is 0 before anyone
    //   enters (nothing was requested) and goes back to 0 on titles with no
    //   Wikiquote page — which are the MAJORITY of series (measured: 2 of 12;
    //   in movies, 11 of 14 have one). If the count dropped to zero after
    //   loading, the section would vanish UNDER the focus that had just entered
    //   it, which is the worst possible outcome for the D-pad.
    //
    // So the section stays, and what answers for emptiness is the drawing: the
    // two panels say, each with its own module's phrase, that the source does
    // not have that title. Emptiness stated is information; a section that
    // disappears is a defect. Even so it does not exist without an IMDb id:
    // without it there is nothing to ask either Wikidata or Wikiquote, and the
    // empty phrase would be about a query that never happened.
    case SEC_FRASES:
      return (ci && ci->imdb[0]) ? 1 : 0;
  }
  return 0;
}

// The primary button is A SINGLE ONE, and it CHANGES LABEL according to the
// state: "Reproduzir" when it was never opened, "Retomar TxEy" when there is
// progress.
//
// The second button ("Assistir do comeco") came back through issue #46: it
// appears only when there is progress the player would resume — primary
// "Retomar", secondary "do comeco". Without progress it does not exist and the
// row stays as before.
// HOW MANY CIRCULAR ONES, and the answer depends on the type. MEASURED in the
// two captures from the device: the MOVIE ("Ma") has three — more, "already
// watched" eye and trailer — and the SERIES ("Lioness") has TWO, without the
// eye. It makes sense and is not an oversight of the reference: "watched" on a
// series is per episode, and the episode list right below already marks that
// one by one; an eye on the hero would have to mean "the whole series", which
// is not something Trakt keeps per title.
//
// This file drew THREE in both cases.
static int temInicio(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  // The SAME criterion as the player (player.c: retomarPct): saved progress
  // below 90. On a series, only when the target episode is the "Retomar" — with
  // an episode in focus on the row (origem 1) the primary plays THAT episode
  // and there is no resume to undo.
  if (!ehSerie()) return ci->progresso > 0 && ci->progresso < 90;
  { int t0 = 0, e0 = 0, de = 0;
    return episodioAlvo(&t0, &e0, &de) && de == 2; }
}
// THE FIFTH CIRCULAR: "Recomendar a um amigo".
//
// IT ONLY EXISTS IF THE PACKAGE HAS THE SERVICE. Without NUVIO_REC_URL
// compiled in, recomenda_ativo() is 0 and the button does not appear — the
// same rule as the poster's menu item and the Social tab, and for the same
// reason: the owner publishes builds without the URL, and a circular that only
// gives an error is worse than no circular.
//
// And only on movies and series, like the menu item: a channel and an event
// have no stable IMDb for the friend to open on the other side.
static int temRecomendar(void) {
  const CatItem *ci = cat_item(idx);
  if (!recomenda_ativo() || !ci || !ci->imdb[0]) return 0;
  return !strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series");
}
// THE "LEMBRAR-ME" BUTTON, and the two conditions for it to exist.
//
// ONLY ON A SERIES WITH A FUTURE DATE. A series that is ended, cancelled or
// has no announced date gets no button: a "Lembrar-me" with no day to remind
// is exactly the empty promise this work exists not to make.
//
// IT IS A CIRCULAR, and the label is gone. The owner's request after seeing
// the capture of the pill: "aqui ser so o relogio e quando tiver ativo ele
// ficar um verdinho bonito". The old objection to a circular was that there
// was no glyph of its own — that stopped holding when the alarm clock entered
// the art package, and it is the only glyph on the row that MOVES, so from
// 3 m it is the easiest to find, not the hardest.
//
// The STATE is still said in words, and not only in color: with the button in
// focus, the line right above it (the same one that says "Proximo episodio
// T3E9 · em 3 dias") starts saying the name and state of the button. See the
// note in desenhaLembrete: this app has no screen-reader channel, and every
// circular in it is mute — this is the only surface where a name fit without
// pushing the grid measured on the device.
static int temLembrar(void) {
  const CatItem *ci = cat_item(idx);
  if (!ehSerie() || !ci || !ci->imdb[0]) return 0;
  return agenda_pode_lembrar(ci->imdb);
}
static const char *rotuloLembrar(void) {
  const CatItem *ci = cat_item(idx);
  return i18n(ci && agenda_lembrete(ci->imdb) ? "Lembrete ativo" : "Lembrar-me");
}
// Instant the owner turned the reminder on, so the alarm clock plays through
// in the frame following OK. 0 = there was no toggle in this session.
static Uint32 lembreteEm;
// "TROCAR ARTE" (#142): the LAST circular on the row, after recommend. Only
// movies and series with an id — it is the id that stores the choice
// (arteescolha.h), and a channel and an event have no backdrop from any source
// to choose.
static int temArte(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || (!ci->imdb[0] && ci->tmdb <= 0)) return 0;
  return !strcmp(ci->tipo, "movie") || !strcmp(ci->tipo, "series");
}
// TRAILER BUTTON (1.6, "Botão de trailer"): the LAST circular. Plays the
// title's trailer full screen, muted, with UP for sound (trailer.c). Only where
// the app plays trailers itself and the title has an IMDb id, which is what the
// Apple and IMDb lookups use. Shown before the lookup answers, so the row does
// not grow under the focus; a title without a trailer says so on OK.
static int temTrailer(void) {
  const CatItem *ci = cat_item(idx);
  if (!ajustes_botao_trailer() || !ci || strncmp(ci->imdb, "tt", 2)) return 0;
  return trailer_suportado();
}
// SHUFFLE (Roro's pick, 2026-12-07; NuvioTV 1.1 has a random episode picker):
// the very last circular, series only. OK plays a random aired episode from the
// start, for the sitcoms that get rewatched in no order. Specials (season 0)
// and episodes that haven't aired yet (the agenda's next one and after) are left out.
static int sorteioUltT, sorteioUltE;  // last pick, so two presses differ
static int epSorteavel(const CatEp *ep, int proxT, int proxE) {
  if (!ep || ep->temporada <= 0 || ep->episodio <= 0) return 0;
  if (proxT > 0 && (ep->temporada > proxT ||
                    (ep->temporada == proxT && ep->episodio >= proxE))) return 0;
  return 1;
}
static void proximoNaoExibido(int *t, int *e) {
  const CatItem *ci = cat_item(idx);
  const AgItem *r = ci ? agenda_registro(ci->imdb) : NULL;
  *t = *e = 0;
  if (r && r->dataProx[0] && r->temporada > 0 && agenda_dias(r->dataProx) > 0) {
    *t = r->temporada; *e = r->episodio;
  }
}
static int nSorteaveis(void) {
  int i, n = 0, pt, pe;
  proximoNaoExibido(&pt, &pe);
  for (i = 0; i < cat_n_episodios(idx); i++)
    if (epSorteavel(cat_episodio(idx, i), pt, pe)) n++;
  return n;
}
static int temSorteio(void) {
  return ehSerie() && nSorteaveis() >= 2;
}
static int sortear(void) {
  int i, n, k, pt, pe, tent;
  n = nSorteaveis();
  if (n < 2) return 0;
  proximoNaoExibido(&pt, &pe);
  for (tent = 0; tent < 4; tent++) {
    k = (int)((unsigned)rand() % (unsigned)n);
    for (i = 0; i < cat_n_episodios(idx); i++) {
      const CatEp *ep = cat_episodio(idx, i);
      if (!epSorteavel(ep, pt, pe)) continue;
      if (k-- == 0) {
        sorteioT = ep->temporada; sorteioE = ep->episodio;
        break;
      }
    }
    if (sorteioT != sorteioUltT || sorteioE != sorteioUltE) break;
  }
  sorteioUltT = sorteioT; sorteioUltE = sorteioE;
  return sorteioT > 0;
}
// SOUND (Roro, 07/12): the very last circular, ONLY while the muted background
// trailer is playing on the page. OK toggles its sound (speaker / crossed
// speaker). Being last, it appearing or going never moves another button.
static int temSom(void) {
  return trailer_aberto() && !trailer_cheia() && trailer_som_disponivel() && trailer_tocando();
}
static int nBotoesSemSom(void) {
  return (ehSerie() ? 3 : 4) + (temInicio() ? 1 : 0) + (temLembrar() ? 1 : 0)
         + (temRecomendar() ? 1 : 0) + (temArte() ? 1 : 0) + (temTrailer() ? 1 : 0)
         + (temSorteio() ? 1 : 0);
}
static int nBotoes(void) {
  return nBotoesSemSom() + (temSom() ? 1 : 0);
}

// Which ACTION is at position `n` of the row. The actions have fixed numbers
// (0 primary, 1 list, 2 watched, 3 sources, 4 start) because detail_evento
// decides by them; what changes with the type is which positions exist.
// Without this translation, on the series the second circular (which is the
// sources one) would fire "mark watched". When temInicio, position 1 is the
// secondary text button and the circulars slide one to the right.
enum { ACAO_PRIMARIO = 0, ACAO_LISTA = 1, ACAO_ASSISTIDO = 2, ACAO_FONTES = 3,
       ACAO_INICIO = 4, ACAO_RECOMENDAR = 5, ACAO_LEMBRAR = 6, ACAO_ARTE = 7,
       ACAO_TRAILER = 8, ACAO_SORTEIO = 9, ACAO_SOM = 10 };
static int acaoEm(int n) {
  if (temSom() && n == nBotoesSemSom()) return ACAO_SOM;
  if (temInicio()) {
    if (n == 1) return ACAO_INICIO;
    n--;
  }
  // "Lembrar-me" is the SECOND text button, and the discount comes before the
  // count of circulars — for the same reason as temInicio's: without it a
  // circular's position would slip and OK would fire the neighbor's action.
  if (temLembrar()) {
    if (n == 1) return ACAO_LEMBRAR;
    n--;
  }
  // RECOMMEND IS THE LAST ON THE ROW and the check comes BEFORE the series
  // jump: with 3 circulars on a series, the last position is n == 3, and the
  // rule below would return 4 — which is ACAO_INICIO, the text button. OK there
  // would open "assistir do comeco" from a send circular.
  // "Trocar arte" comes AFTER recommend, and the count is the same: the last
  // position on the row, before the series jump.
  if (temSorteio() && n == (ehSerie() ? 3 : 4) + (temRecomendar() ? 1 : 0) + (temArte() ? 1 : 0)
                          + (temTrailer() ? 1 : 0))
    return ACAO_SORTEIO;
  if (temTrailer() && n == (ehSerie() ? 3 : 4) + (temRecomendar() ? 1 : 0) + (temArte() ? 1 : 0))
    return ACAO_TRAILER;
  if (temArte() && n == (ehSerie() ? 3 : 4) + (temRecomendar() ? 1 : 0))
    return ACAO_ARTE;
  if (temRecomendar() && n == (ehSerie() ? 3 : 4)) return ACAO_RECOMENDAR;
  if (n >= 2 && ehSerie()) return n + 1;   // serie pula o olho
  return n;
}

void detail_evento(const SDL_Event *e) {
  if (saindo) return;
  if (e->type == SDL_KEYDOWN && sorteioT) sorteioT = sorteioE = 0;
  // FULL-SCREEN TRAILER eats the keyboard: OK pauses, Back closes. The
  // background autoplay does not go through here — it has no keyboard, the page
  // carries on with its own, and anything that takes the page off the top
  // closes it (detail_atualizar).
  if (trailer_cheia() && trailer_evento(e)) return;
  // "TROCAR ARTE" EATS EVERYTHING while open (#142): it is the most recent thing
  // on screen, and its Back closes only it.
  if (trocaarte_aberto()) { trocaarte_evento(e); return; }
  // CINEMA MODE: the first key only brings the text block back (the trailer
  // keeps going); Back closes the trailer and stays on the page.
  // SOUND OF THE BACKGROUND TRAILER (Roro, 07/12): CH+ / CH- / GREEN work
  // anywhere on the page, cinema mode included, without bringing the text back.
  if (trailer_aberto() && !trailer_cheia() && trailer_tecla_som(e)) return;
  if (trailerCopyOculta && e->type == SDL_KEYDOWN && !e->key.repeat) {
    SDL_Keycode kc = e->key.keysym.sym;
    trailerCopyOculta = 0;
    if (kc == SDLK_AC_BACK || kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || kc == SDLK_DELETE ||
        e->key.keysym.scancode == NV_SCANCODE_BACK) trailer_fechar();
    return;
  }

  // THE WATCHED MENU EATS THE EVENTS. Same rule as the person sheet just
  // below: it is the most recent thing on screen and it is what the person is
  // looking at.
  if (episodios_menu_aberto()) {
    episodios_menu_evento(e);
    // "Fontes deste episodio" is the door the long press took from the card:
    // before it, any OK there opened the sources.
    if (episodios_menu_pediu_fontes()) pedFontes = 1;
    return;
  }

  // THE PERSON SHEET eats the events while it is open. It is another screen and
  // not a section of this one: letting the title screen keep responding
  // underneath would make the arrow move two things at once.
  //
  // The `return` at the end of this block is what makes that hold. It already
  // existed, but the brace that opened it ALSO enclosed the two blocks below —
  // the arrows in "Avaliações" and the navigation/OK of "Mais como este" and
  // "Coleção" were inside `if (pessoaAberta)` requiring `!pessoaAberta`, that
  // is, they never ran. That is why it was impossible to move or open anything
  // in the recommendations: the code was written and unreachable.
  if (pessoaAberta) {
    if (e->type != SDL_KEYDOWN) return;
    { int n = pessoa_n_creditos();
      switch (e->key.keysym.sym) {
        case SDLK_LEFT:  if (pessoaFoco > 0) pessoaFoco--; return;
        case SDLK_RIGHT: if (pessoaFoco + 1 < n) pessoaFoco++; return;
        case SDLK_UP:
          if (pessoaFoco >= PES_POR_LINHA) pessoaFoco -= PES_POR_LINHA;
          if (pessoaFoco / PES_POR_LINHA < pessoaLinha) pessoaLinha--;
          return;
        case SDLK_DOWN:
          if (pessoaFoco + PES_POR_LINHA < n) pessoaFoco += PES_POR_LINHA;
          // The grid SCROLLS when the focus goes past the second visible row. Two
          // rows fit on screen; the third onward comes in pushing.
          if (pessoaFoco / PES_POR_LINHA > pessoaLinha + 1) pessoaLinha++;
          return;
        case SDLK_AC_BACK: pessoaAberta = 0; return;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: {
          // Opens the title, when it is one the catalog already has a meta for.
          // The one who actually switches is the router (app.c) — only the
          // request leaves from here.
          //
          // A credit that is NOT in the catalog opens nothing, on purpose:
          // without meta there are no episodes, cast or source, and an empty
          // detail screen is worse than the button not responding. Fetching
          // meta on demand is separate work.
          const char *id = pessoa_credito_imdb(pessoaFoco);
          int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
          if (alvo >= 0) { pedAbrir = alvo; pessoaAberta = 0; }
          // Not in the catalog: fetches the meta and opens it when it arrives. The
          // one who finishes the job is the router, which already follows the
          // result. The credit almost never carries an imdb_id, so the normal
          // path is through the TMDB id.
          else if (id[0]) { desc_pedir_titulo(id); pessoaAberta = 0; }
          else if (pessoa_credito_tmdb(pessoaFoco) > 0) {
            desc_pedir_titulo_tmdb(pessoa_credito_tmdb(pessoaFoco),
                                   pessoa_credito_tipo(pessoaFoco));
            pessoaAberta = 0;
          }
          return; }
        default: break;
      } }
    if (e->key.keysym.scancode == NV_SCANCODE_BACK) pessoaAberta = 0;
    return;
  }
    // The "Mais como este" tab is a VERTICAL LIST inside the cast row. While it
  // is open, up/down move within it instead of switching rows — it is the same
  // as the web, where the list has its own focus.
  // In the per-episode rating panel, left/right switch SEASON.
  if (e->type == SDL_KEYDOWN && foco.fileira == SEC_ELENCO && !pessoaAberta &&
      abaIdDe(abaInfo) == ABA_AVALIACOES && ehSerie() &&
      extras_n_temporadas() > 0) {
    int nt = extras_n_temporadas();
    // The charts below switch along with it, right away, if they were already open.
    if (e->key.keysym.sym == SDLK_RIGHT && ratTemp + 1 < nt) { ratTemp++; if (audAberta) abrirAudiencia(); return; }
    if (e->key.keysym.sym == SDLK_LEFT  && ratTemp > 0)      { ratTemp--; if (audAberta) abrirAudiencia(); return; }
  }

  // On the episode bars (1.5.108) left/right switch season as well: the bars
  // are where the person is reading, and the grid that owns the choice may be
  // scrolled off the top.
  if (e->type == SDL_KEYDOWN && foco.fileira == SEC_AUD_ARCO && ehSerie() &&
      extras_n_temporadas() > 0) {
    int nt = extras_n_temporadas();
    if (!ratSinc) { int t0 = audTemp(); if (t0 >= 0) ratTemp = t0; ratSinc = 1; }
    if (e->key.keysym.sym == SDLK_RIGHT && ratTemp + 1 < nt) { ratTemp++; abrirAudiencia(); return; }
    if (e->key.keysym.sym == SDLK_LEFT  && ratTemp > 0)      { ratTemp--; abrirAudiencia(); return; }
  }

  // "Mais como este" and "Colecao" are the SAME vertical list, only the source
  // changes.
  if (e->type == SDL_KEYDOWN && foco.fileira == SEC_ELENCO && !pessoaAberta &&
      (abaIdDe(abaInfo) == ABA_RELACIONADOS || abaIdDe(abaInfo) == ABA_COLECAO)) {
    int col = (abaIdDe(abaInfo) == ABA_COLECAO);
    int n = col ? extras_n_colecao() : extras_n_relacionados();
    if (n > 7) n = 7;
    switch (e->key.keysym.sym) {
      // "Mais como este" is a row of posters: it moves HORIZONTALLY. The
      // collection stays a vertical list.
      case SDLK_RIGHT: if (!col && relFoco + 1 < n) { relFoco++; return; } break;
      case SDLK_LEFT:  if (!col && relFoco > 0)     { relFoco--; return; } break;
      case SDLK_DOWN: if (col && relFoco + 1 < n) { relFoco++; return; } break;
      case SDLK_UP:   if (col && relFoco > 0)     { relFoco--; return; } break;
      case SDLK_RETURN:
      case SDLK_KP_ENTER: {
        if (col) {
          // The collection part carries only the TMDB id; the path is the same as an
          // actor's credit.
          long t = extras_colecao_tmdb(relFoco);
          if (t > 0) desc_pedir_titulo_tmdb(t, "movie");
        } else {
          const char *id = extras_relacionado_imdb(relFoco);
          // "tmdb:<id>" = TMDB recommendation (tmdb_use_more_like_this): it has no
          // imdb until the meta arrives, so it opens directly by the TMDB id.
          if (!strncmp(id, "tmdb:", 5))
            desc_pedir_titulo_tmdb(atol(id + 5), ehSerie() ? "tv" : "movie");
          else {
            int alvo = cat_indice_por_imdb(id);
            if (alvo >= 0) pedAbrir = alvo;
            else if (id[0]) desc_pedir_titulo(id);
          }
        }
        return; }
      default: break;
    }
    // UP on the first item and DOWN on the last fall into the normal behavior
    // and leave the list — otherwise the focus gets stuck in it.
  }



  // THE QUOTES ARE A VERTICAL LIST, like the "Coleção" tab: up and down move
  // INSIDE it. The section has a single column on purpose (see secaoN), so
  // there is nothing to do with left/right here.
  //
  // AT THE ENDS THE EVENT PASSES ON and the focus leaves the section — the same
  // rule as the collection, and what keeps the last section of the document
  // from becoming a trap that you can only leave with Back.
  if (e->type == SDL_KEYDOWN && nivel >= 1 && foco.fileira == SEC_FRASES &&
      !pessoaAberta && seriefrases_n() > 0) {
    int i = seriefrases_selecionado(), n = seriefrases_n();
    if (e->key.keysym.sym == SDLK_DOWN && i + 1 < n) {
      seriefrases_selecionar(i + 1); return;
    }
    if (e->key.keysym.sym == SDLK_UP && i > 0) {
      seriefrases_selecionar(i - 1); return;
    }
  }

  if (e->type == SDL_KEYDOWN && (e->key.keysym.sym == SDLK_RETURN ||
                                 e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (!okDesceEm) okDesceEm = SDL_GetTicks();
    return;
  }
  if (e->type == SDL_KEYUP && (e->key.keysym.sym == SDLK_RETURN ||
                               e->key.keysym.sym == SDLK_KP_ENTER)) {
    Uint32 dur;
    // RELEASING without having PRESSED is not a click. Without this guard the
    // detail played by itself when opened: the OK pressed on the home delivers
    // the KEYDOWN to the home (which opens the detail) and the KEYUP ALREADY
    // ARRIVES HERE, with nivel 0 and button 0 — which is exactly "Reproduzir".
    // You can see it the way the owner described it: "clica num titulo e ele ja
    // clica duas vezes e inicia".
    //
    // Before, this did not show because the button lived on level 1 and the
    // orphan KEYUP fell into no case. Moving the buttons to level 0 (which is
    // where the web puts them) uncovered the defect that already existed.
    if (!okDesceEm) return;
    dur = SDL_GetTicks() - okDesceEm;
    okDesceEm = 0;
    if (nivel == 0) {
      // FIXED order: primary, add to list, mark as watched, sources.
      //
      // The eye button fell into the `else` and opened the SOURCES sheet — it
      // never marked anything, despite the icon. Now it has its own request.
      int acao = acaoEm(botao);
      if (acao == ACAO_PRIMARIO) {
        if (dur >= NV_HOLD_MS) pedFontes = 1; else pedReproduzir = 1;
      } else if (acao == ACAO_INICIO) {
        // "Assistir do comeco" (issue #46): same path as the primary, but the
        // router zeroes THIS session's resume after arming the episode.
        pedDoInicio = 1;
      } else if (acao == ACAO_LEMBRAR) {
        // Toggles right away and SAVES. There is no confirmation or sheet: the state
        // comes back in the button's own label, which is the only place the owner
        // will look for it.
        const CatItem *ci = cat_item(idx);
        if (ci && ci->imdb[0]) {
          agenda_alternar_lembrete(ci->imdb);
          lembreteEm = SDL_GetTicks();
        }
      } else if (acao == ACAO_LISTA) {
        pedMarcar = 1;
      } else if (acao == ACAO_ASSISTIDO) {
        pedAssistido = 1;
      } else if (acao == ACAO_TRAILER) {
        botaoTrailerPedido = SDL_GetTicks();
      } else if (acao == ACAO_SOM) {
        trailer_definir_som(!trailer_som());
      } else if (acao == ACAO_SORTEIO) {
        // From the start, like "Watch from the beginning": a random rewatch
        // shouldn't land in the middle of an old resume point.
        if (sortear()) { trailer_fechar(); pedDoInicio = 1; }
      } else if (acao == ACAO_ARTE) {
        // The choice screen eats the keyboard until it closes (top of detail_evento).
        trailer_fechar();
        trocaarte_abrir(cat_item(idx));
      } else if (acao == ACAO_RECOMENDAR) {
        // THE SAME MODAL AS THE POSTER MENU, and not a second copy of it: see
        // recenviar.h. Open, it sits above this screen in app.c's router and
        // receives the D-pad until it closes.
        const CatItem *ci = cat_item(idx);
        if (ci) recenviar_abrir(ci);
      } else {
        pedFontes = 1;
      }
    } else if (foco.fileira == SEC_RELACIONADOS) {
      // MOVIE: "Mais como este" is its own section. Same destination as the series
      // path — opens from the catalog when we already have meta, otherwise it
      // requests and the router finishes when it arrives. "tmdb:<id>" = TMDB
      // recommendation.
      const char *id = extras_relacionado_imdb(foco.coluna);
      if (!strncmp(id, "tmdb:", 5))
        desc_pedir_titulo_tmdb(atol(id + 5), "movie");
      else {
        int alvo = id[0] ? cat_indice_por_imdb(id) : -1;
        if (alvo >= 0) pedAbrir = alvo;
        else if (id[0]) desc_pedir_titulo(id);
      }
    } else if (foco.fileira == SEC_TEMPORADAS && dur >= NV_HOLD_MS) {
      // LONG PRESS ON THE TAB: the season menu (issue #108, "Pressing
      // 'Season' brings up option to mark all as watched"). The short tap
      // keeps switching tabs — it is the everyday gesture, and marking the whole
      // season must not slip out by mistake on a plain OK. The held tab becomes
      // the chosen one, so the checks that change are in the list that appears
      // behind it.
      temporada = foco.coluna;
      irParaTemporada(temporada, 0);
      episodios_menu_temporada(idx, temporadaEm(foco.coluna));
    } else if (foco.fileira == SEC_TEMPORADAS) {
      // Switching tabs FETCHES the season. Before, only the highlight changed and
      // the list stayed the same, which made the tab look broken.
      temporada = foco.coluna;
      irParaTemporada(temporada, 1);
    } else if (foco.fileira == SEC_ELENCO && abaIdDe(abaInfo) == ABA_ELENCO) {
      // OK on a face opens the person's FILMOGRAPHY. It is the web's
      // `openCastDetail` (metaDetailsScreen.js:6165); here OK on the cast did
      // nothing.
      const CatItem *ci = cat_item(idx);
      if (ci && foco.coluna < ci->nElenco && ci->elenco[foco.coluna].tmdb > 0) {
        pessoa_pedir(ci->elenco[foco.coluna].tmdb,
                     ci->elenco[foco.coluna].nome,
                     ci->elenco[foco.coluna].foto);
        pessoaAberta = 1;
        pessoaFoco = 0;
        pessoaLinha = 0;
      }
    } else if (foco.fileira == SEC_ABAS_INFO) {
      abaInfo = foco.coluna;
    } else if (foco.fileira == SEC_COMENTARIOS && foco.coluna < nPilulasCom()) {
      // "Série | Episódio": the pill chooses the source of the cards (see the note
      // in detail_atualizar on why it is not on passing the focus).
      comentEp = foco.coluna;
    } else if (foco.fileira == SEC_TRAILERS) {
      // OK on a trailer. Where there is a page (Samsung), the trailer plays HERE,
      // full screen and with sound, behind the canvas (trailer.h) — it was #82:
      // the TV's browser opened on top and the person did not know how to go
      // back. On LG the webOS browser remains: the native app has nowhere to
      // embed a YouTube player.
      //
      // Sound: only where the source has it (LG). On Samsung the full screen is
      // mute — Apple there is video only and the owner does not want to switch to
      // YouTube for sound.
      const char *u = trailer_suportado() ? trailerFonte(foco.coluna, NULL) : NULL;
      if (u) {
        trailerEtapa = 0; trailerPrazo = 0;   // full screen: only the keyboard closes
        trailerPedido(u);
      }
#ifdef __EMSCRIPTEN__
      // SAMSUNG: NEVER the browser (#136). The wgt's window.open swapped the
      // app's own page for youtube.com/watch — it played, but with no Back to
      // Nuvio. With no source in the setting's order (e.g. "IMDb" fixed and the
      // title without IMDb), the focused card is still a YouTube video: it plays
      // HERE, full screen, and Back closes it (trailer_evento).
      else if (trailer_suportado() && foco.coluna < extras_n_trailers() &&
               extras_trailer_yt(foco.coluna)[0]) {
        GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
        trailerEtapa = 0; trailerPrazo = 0;
        trailer_abrir(extras_trailer_yt(foco.coluna), tela, 0, 1);
      }
#else
      else extras_trailer_abrir(foco.coluna);
#endif
    } else if (foco.fileira == SEC_ESTUDIOS) {
      // OK on a logo opens that production company/network's browse in vertudo — it
      // is the same synthetic TMDB folder that the collections use (issue #44),
      // assembled on the spot. Without a numeric id there is no endpoint to call:
      // OK does nothing instead of guessing by name.
      //
      // vertudo_colecao keeps the folder's POINTER, not a copy — that is why the
      // struct is static and not local.
      static ColFolder pasta;
      long tmdbId = extras_estudio_tmdb(foco.coluna);
      if (tmdbId > 0) {
        memset(&pasta, 0, sizeof pasta);
        snprintf(pasta.title, sizeof pasta.title, "%s",
                 extras_estudio_nome(foco.coluna));
        snprintf(pasta.sources[0].prov, sizeof pasta.sources[0].prov, "tmdb");
        snprintf(pasta.sources[0].tmdbTipo, sizeof pasta.sources[0].tmdbTipo,
                 "%s", extras_estudio_rede(foco.coluna) ? "NETWORK" : "COMPANY");
        pasta.sources[0].tmdbId = tmdbId;
        snprintf(pasta.sources[0].midia, sizeof pasta.sources[0].midia,
                 "%s", ehSerie() ? "TV" : "MOVIE");
        pasta.nSources = 1;
        vertudo_colecao(&pasta);
        // vertudo lives BELOW the detail in the screen stack: events only reach it
        // when the detail is not open, and the drawing likewise. Without
        // `saindo` the list opened hidden behind the page — and only showed up
        // when the person gave up and went back to the home.
        saindo = 1;
      }
    } else if (foco.fileira == SEC_EPISODIOS) {
      // LONG PRESS OPENS THE WATCHED MENU; the short tap keeps opening the
      // sources, which is what this card has always done.
      //
      // "marcar este / ate aqui / a temporada inteira" has existed since 1.0.25
      // and was UNREACHABLE from here: the menu only lived inside the episodes
      // sheet, and the sheet only opens from inside the player. Whoever was on
      // the detail page — which is where anyone would look for it — held the
      // card and saw the sources.
      const CatEp *ep = cat_episodio(idx, epAbsoluto(foco.coluna));
      const CatItem *ci = cat_item(idx);
      if (dur >= NV_HOLD_MS && ep)
        episodios_menu_visto(idx, ep->temporada, ep->episodio, ep->nome);
      else
        // ISSUE #57, SECOND ROUND. The short tap on the episode card ALWAYS opened
        // the sources sheet — and this is the card on which a person presses OK
        // to resume a series. "Retomar" ended in "pick a link again", which is
        // the reporter's description word for word.
        //
        // THE FIRST FIX ONLY HELD FOR HALF THE PEOPLE, and the reporter came
        // back saying the defect continued. It played directly only when there
        // was a REMEMBERED source (fontepref_tem), and fontepref_guardar() is
        // called in a single place: when the person picks the source BY HAND, in
        // the sheet (app.c, in stream_folha_escolheu). What the automatic picks
        // does not become a preference, on purpose. That is, whoever never
        // opened the sheet never had a preference, fell into the `else` and saw
        // the sheet again — the fix's condition excluded exactly the people who
        // complained the most.
        //
        // Now it always plays, which is what "Retomar" means. If the app knows
        // how to pick a source on its own on the FIRST playback, it knows how to
        // pick on resume; there is nothing to ask here. The remembered one, when
        // it exists, still goes to the front of the check queue in app.c.
        //
        // THE SHEET DID NOT BECOME UNREACHABLE, which was the reason it was in
        // this tap: the hold on this same card opens the episode menu, which has
        // "Fontes deste episodio" (episodios.c), and the hold on the primary
        // button opens the title's sheet (see the NV_HOLD_MS branch above).
        // Whoever wants to change source has two paths; whoever wants to keep
        // watching has the short tap, which is the common case.
        pedReproduzir = 1;
    }
    return;
  }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  // Any other key while OK is down cancels the hold: the release that follows
  // is not a click on whatever the arrow moved to.
  if (okDesceEm && k != SDLK_RETURN && k != SDLK_KP_ENTER) okDesceEm = 0;

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    if (nivel > 0) nivel = 0; else saindo = 1;
    return;
  }
  if (nivel == 0) {
    if (k == SDLK_UP) { saindo = 1; pediuMenu = 1; return; }
    if (k == SDLK_DOWN) {
      // Going down from the hero lands on the first FOCUSABLE row. A movie has
      // no seasons or episodes, and stopping on an empty row left the D-pad
      // unresponsive. It has to be secaoColunas and not secaoN: the trailers
      // are DRAWN but do not accept focus, and a movie with no cast would land
      // on them.
      //
      // THE COLUMN COMES FROM MEMORY, not from zero. Issue #43: pinning 0 here
      // threw away the season and episode that detail_abrir seeded into
      // colunaLembrada — the seasons row always opened on the first tab, and it
      // is what would switch the episode list to the wrong season on the next
      // frame (see the synchronizer in detail_atualizar).
      for (int r = 0; r < N_SECOES; r++)
        if (secaoColunas(r) > 0) {
          int alvo = foco.colunaLembrada[r];
          if (alvo >= secaoColunas(r)) alvo = secaoColunas(r) - 1;
          if (alvo < 0) alvo = 0;
          foco.fileira = r; foco.coluna = alvo; nivel = 1;
          break;
        }
    }
    else if (k == SDLK_RIGHT) { if (botao < nBotoes() - 1) botao++; }
    else if (k == SDLK_LEFT && botao > 0) botao--;
    return;
  }
  // The guard that was here blocked going DOWN from the tabs whenever the
  // chosen tab was not "Criador e elenco" — and with that locked access to
  // "Mais como este", "Coleção" and "Comentários", whose navigation code was
  // already written just above and never reached.
  //
  // It is no longer needed: secaoN returns the count OF THE ACTIVE TAB, so the
  // row either has real columns (and the focus lands on what is drawn) or has
  // zero, and focus_mover skips it on its own.
  if (k == SDLK_RIGHT)      focus_mover(&foco, 1, 0);
  else if (k == SDLK_LEFT)  (void)focus_mover(&foco, -1, 0);
  else if (k == SDLK_DOWN)  focus_mover(&foco, 0, 1);
  else if (k == SDLK_UP)    { if (!focus_mover(&foco, 0, -1)) nivel = 0; }
}

// Item width and horizontal step of each row. Season and information tab have
// VARIABLE width (they come from the text), and so their step is not a
// constant like the episode's.
static float larguraItem(int r, int c) {
  switch (r) {
    case SEC_TEMPORADAS:  return larguraTemporada(c);
    case SEC_EPISODIOS:   return epW();
    case SEC_ABAS_INFO:   return larguraAbaInfo(c);
    case SEC_TRAILERS:     return NV_DETF_TR_W;
    case SEC_RELACIONADOS: return REL_CARD_W;
    case SEC_COMENTARIOS:
      return (c < nPilulasCom()) ? larguraPilulaCom(rotuloPilulaCom(c)) : COM_CARD_W;
    // The table is a single block, the width of the divider. Falling into
    // `default` would give it the width of a cast avatar, and horizontal culling
    // would cut the table off the screen.
    case SEC_ESTUDIOS:    return EST_CARD_W;
    case SEC_DETALHES:    return NV_DETF_DET_W;
    // A single block the width of the content: the charts and the two quote
    // panels take up the whole strip. Falling into `default` would give them
    // the width of an avatar and the horizontal clipping would cut everything
    // off the screen.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_FRASES:      return NV_TELA_W - NV_DETP_X * 2;
    default:              return NV_DETP_EL_W;
  }
}
// x of item `c` INSIDE the row (before horizontal scrolling).
static float xItem(int r, int c) {
  float x = NV_DETP_X;
  for (int k = 0; k < c; k++) {
    if (r == SEC_EPISODIOS) { x += epPasso(); continue; }
    if (r == SEC_ELENCO)    { x += NV_DETP_EL_PASSO; continue; }
    if (r == SEC_TRAILERS)  { x += NV_DETF_TR_PASSO;  continue; }
    if (r == SEC_RELACIONADOS) { x += REL_CARD_W + REL_CARD_GAP; continue; }
    if (r == SEC_ESTUDIOS)     { x += EST_CARD_W + EST_GAP; continue; }
    if (r == SEC_COMENTARIOS) {
      // The pills add width + gap; the CARDS restart at NV_DETP_X because they
      // sit on a lower LINE. xItem stops being monotonic in this row, and that
      // is fine: horizontal scrolling only consults the FOCUSED column, never
      // the whole sequence.
      int np = nPilulasCom();
      if (c <= np) x += larguraPilulaCom(rotuloPilulaCom(k)) + COM_PILL_GAP;
      else if (k >= np) x = NV_DETP_X + (float)(c - np) * (COM_CARD_W + COM_CARD_GAP);
      continue;
    }
    if (r == SEC_DETALHES)  { continue; }   // coluna unica: sempre em NV_DETP_X
    // Audience has one column per EPISODE, but they are not items side by
    // side: they are positions inside a chart that takes up the whole strip.
    // All start at NV_DETP_X, and what marks the chosen one is
    // serieaud_selecionar. Quotes likewise, with the single column.
    if (EH_AUD(r) || r == SEC_FRASES) continue;
    if (r == SEC_TEMPORADAS) x += larguraTemporada(k) + NV_DETP_TEMP_GAP;
    else x += larguraAbaInfo(k) + NV_DETP_ABA_SEP * 2 + 9.0f;  // 9 = largura do "|"
  }
  return x;
}

// Recounts each section's columns every frame.
//
// detail_abrir's focus_iniciar freezes nColunas with what EXISTS AT THE MOMENT
// of opening — and the episodes, seasons and cast arrive FROM THE NETWORK,
// seconds later. With the count stuck at zero focus_mover refuses any lateral
// step (`novo < nColunas[fileira]` never passes), which is the reported
// defect: "a lista de episodios nao mexe para os lados".
//
// It returns early when nothing changed, so it costs N integer comparisons.
// Same pattern as the home's sincronizarFileiras(), for the same reason: whoever
// fills the catalog is another thread.
// How many of the section's columns accept FOCUS. It is not always the same as
// secaoN, which says how many are DRAWN.
//
// Trailers are the case: the cards appear, but do not receive focus. This port
// has no YouTube player, and the rule already written twice in this code — the
// trailer button removed from the hero, the YouTube glyph swapped on the third
// circular — is that a control that promises what it does not deliver is worse
// than its absence. Skipping the row hides nothing: going down from Cast to
// Details the scroll passes over the trailers and they stay visible on the way.
static int secaoColunas(int r) {
  // TRAILERS ARE FOCUSABLE. They were left out of focus for a while, on the
  // argument that this port does not play YouTube and a control that promises
  // what it does not deliver is worse than its absence — the same rule that took
  // the trailer button off the hero.
  //
  // The owner asked for the opposite, and is right in this case: skipping the
  // whole row prevents even WALKING through the trailers to read the names, and
  // "nao consigo navegar nos trailers" is a bigger defect than an OK with no
  // effect. The card still has no action on OK while there is no player.
  return secaoN(r);
}

static void sincronizarColunas(void) {
  int r, mudou = 0;
  for (r = 0; r < N_SECOES; r++) {
    int n = secaoColunas(r);
    if (foco.nColunas[r] != n) { foco.nColunas[r] = n; mudou = 1; }
  }
  if (!mudou) return;
  // THE EMPTY LIST IS TRANSIENT, AND CLAMPING ON IT LOST THE EPISODE (#102).
  // cat_definir_tudo zeroes nEps on purpose at every republication of discovery,
  // so the row sits at zero for a few frames; clamping the column to 0 there
  // threw the focus onto the season's first episode and epAncora copied the
  // zero right after — and the carousel "voltava sozinho para o E1" while the
  // person was reading the menu on top. While there are no episodes, the column
  // stays where it was; when they come back, it is RELOCATED by the episode
  // number stored in comEpT/comEpE, which is stable and survives the swap of the
  // catalog block.
  if (foco.nColunas[SEC_EPISODIOS] < 1) return;
  if (comEpT > 0 && comEpE > 0) {
    int c, n = foco.nColunas[SEC_EPISODIOS];
    for (c = 0; c < n; c++) {
      const CatEp *e = cat_episodio(idx, epAbsoluto(c));
      if (e && e->temporada == comEpT && e->episodio == comEpE) {
        if (foco.fileira == SEC_EPISODIOS) foco.coluna = c;
        epAncora = c;
        break;
      }
    }
  }
  if (foco.coluna >= foco.nColunas[foco.fileira])
    foco.coluna = foco.nColunas[foco.fileira] > 0
                ? foco.nColunas[foco.fileira] - 1 : 0;
}

// THE INDEX IS NOT STABLE, AND THIS SCREEN LIVES FOR MINUTES.
//
// `idx` is a position in the catalog array, and cat_definir_tudo SWAPS THE
// WHOLE BLOCK (three points in descoberta.c). Every republication with this
// screen open made the index point to whoever came to occupy that position —
// and the result was the title page switching by itself to another movie.
//
// MEASURED IN THE REPORT, and its three parts fit this cause: "pisca" is the
// block swap; "abre um titulo diferente" is the new occupant; "primeiro abre
// algo de Continuar assistindo" because those items occupy the FIRST positions
// of the catalog, so a title opened from there has index 0..7, which is
// precisely the range the republication rewrites first. And "depois de alguns
// minutos parado" is the periodic sync, which runs every five.
//
// The player did not suffer from this because the sync does not run with it
// open — they thought of it and not of this screen. Issue #16.
//
// The stable identity is the imdb. When the title disappears from the catalog
// (the new catalog may not bring the row it came from), the copy saved at
// opening comes back via cat_acrescentar: better to reinsert it than to leave
// the screen showing another work.
static void revalidarIdx(void) {
  const CatItem *ci;
  int novo;
  if (!idxImdb[0]) return;
  ci = cat_item(idx);
  if (ci && !strcmp(ci->imdb, idxImdb)) return;      // caso comum: nada mudou
  novo = cat_indice_por_imdb(idxImdb);
  if (novo < 0 && idxTemCopia) novo = cat_acrescentar(&idxCopia);
  if (novo < 0) return;                              // nowhere to go: stays
  printf("[detail] catalogo remontou: %s saiu de %d para %d\n",
         idxImdb, idx, novo);
  fflush(stdout);
  idx = novo;
}

// 1 when OK held on the focus now would open the watched menu (the two
// branches of the KEYUP below that test NV_HOLD_MS on level 1).
static int holdAlvo(void) {
  if (nivel == 0 || pessoaAberta || episodios_menu_aberto()) return 0;
  if (foco.fileira == SEC_TEMPORADAS) return foco.nColunas[SEC_TEMPORADAS] > 0;
  if (foco.fileira == SEC_EPISODIOS)
    return cat_episodio(idx, epAbsoluto(foco.coluna)) != NULL;
  return 0;
}

// The hold cue: the card dims a little and a ring fills in its middle, with
// the "more" dots appearing as it completes.
static void desenhaHold(GfxRect r, float a) {
  float w = holdPeso * a, d = 72.0f;
  // Episode card: in the clear art band above the "EPISODE n" label, so the
  // ring never sits on the title or synopsis.
  GfxRect anel = { r.x + (r.w - d) * 0.5f,
                   r.y + (NV_DETP_EP_SELO_Y - d) * 0.5f, d, d };
  if (w < 0.01f) return;
  if (r.h < d + 8.0f) {   // season tab: the ring sits to its right, smaller
    d = r.h - 8.0f; if (d < 24.0f) d = 24.0f;
    anel = (GfxRect){ r.x + r.w + 12.0f, r.y + (r.h - d) * 0.5f, d, d };
  } else {
    gfx_cor(r, NV_DETP_EP_RAIO / r.h, 0, 0, 0, 0.38f * w);
  }
  gfx_cor(anel, 0.5f, 0.04f, 0.045f, 0.05f, 0.72f * w);
  gfx_anel(anel, 0.5f, 4.0f, 1, 1, 1, 0.22f * w);
  { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_anel_progresso(anel, 4.0f, holdVis, ar, ag, ab, w); }
  { float pd = d * 0.11f, gap = d * 0.07f, tot = pd * 3 + gap * 2;
    float x0 = anel.x + (d - tot) * 0.5f, y0 = anel.y + (d - pd) * 0.5f;
    for (int i = 0; i < 3; i++) {
      float on = holdVis * 3.0f - (float)i; on = on < 0 ? 0 : on > 1 ? 1 : on;
      gfx_cor((GfxRect){ x0 + i * (pd + gap), y0, pd, pd }, 0.5f, 1, 1, 1, (0.30f + 0.70f * on) * w);
    } }
}

void detail_atualizar(float dt, Uint32 agora) {
  // `agora` went unused when the season-switch rest period left (see the note
  // further below). It stays in the signature because it is the same as every
  // screen's and app.c calls them all the same way.
  if (!aberto) return;
  // THE HOLD FIRES AT THE THRESHOLD on the cards whose long press opens the
  // watched menu. The KEYUP path stays the single place that decides what a
  // press does: at the threshold it runs now, with the long duration, and the
  // real KEYUP later finds okDesceEm at zero and does nothing.
  { int alvo = holdAlvo();
    float p = 0.0f;
    if (alvo && okDesceEm && agora - okDesceEm >= NV_HOLD_MS) {
      SDL_Event up;
      memset(&up, 0, sizeof up);
      up.type = SDL_KEYUP;
      up.key.keysym.sym = SDLK_RETURN;
      okDesceEm = agora - NV_HOLD_MS;
      detail_evento(&up);
      episodios_menu_consumir_ok();
      holdVis = holdPeso = 0.0f;
    } else if (alvo && okDesceEm && agora - okDesceEm > DET_HOLD_ATRASO_MS) {
      p = (float)(agora - okDesceEm - DET_HOLD_ATRASO_MS) /
          (float)(NV_HOLD_MS - DET_HOLD_ATRASO_MS);
    }
    if (p > 0.0f) { holdVis = p > 1.0f ? 1.0f : p; holdPeso = anim_mola(holdPeso, 1.0f, dt, NV_MOLA_FOCO); }
    else { holdPeso = anim_mola(holdPeso, 0.0f, dt, NV_MOLA_FOCO); if (holdPeso < 0.01f) holdVis = 0.0f; }
  }
  // LEAVING: interrupts the two threads even before the spring finishes.
  // Calling it every frame costs nothing (it is a flag under a mutex) and avoids
  // needing an edge: `saindo` is also set by paths that do not go through Back,
  // like OK on a studio, which opens vertudo and leaves this screen behind.
  if (saindo) { serieaud_fechar(); seriefrases_fechar(); trocaarte_fechar(); }
  revalidarIdx();
  { const CatItem *ci = cat_item(idx);
    if (ci) {
      CatItem edit = *ci;
      if (seriealias_aplicar(&edit)) cat_atualizar_item(idx, &edit);
    } }
  trocaarte_atualizar(dt);
  // OK ON THE CHOICE SCREEN: the art frozen at opening (arteFixa/logoFixo) is
  // exactly the one the person just changed. Release it and ask again — with the
  // choice saved, artehero already returns the new one.
  if (trocaarte_consumir_mudanca()) {
    arteFixa[0] = logoFixo[0] = logoCatalogoFixo[0] = 0;
    arteFixaPoster = 0;
    artehero_logo_sessao_iniciar(cat_item(idx));
  }
  // AUTOMATIC TRAILER, muted, in place of the art (owner, 20/09/2026: "trailer
  // autoplay direto na interface"). Starts NV_TRAILER_ESPERA_MS after the page
  // settles, once per opening, and only while the page is at the top with the
  // hero on display: scrolling, opening a sheet, a menu or leaving closes the
  // video and the art comes back. In full screen (button) the rule is
  // different: only the keyboard closes it.
  if (trailer_suportado()) {
    int topo = !saindo && nivel == 0 && !pessoaAberta && !episodios_menu_aberto() &&
               !trocaarte_aberto() &&
               !pedReproduzir && !pedFontes && !player_aberto() &&
               !protetor_ativo() &&
               pg < 0.05f && scrollY < 1.0f;
    if (!detail_assentado() || !topo) { if (!trailer_cheia()) trailerDesde = 0; }
    else if (!trailerDesde) trailerDesde = agora;
    if (trailer_aberto() && !trailer_cheia() && !topo) trailer_fechar();
    if (saindo && trailer_aberto()) trailer_fechar();
    // THE TRAILER BUTTON: full screen, with sound (DOWN mutes). The background
    // trailer, when it is already playing the same source, just grows.
    if (ytLancadoEm && agora - ytLancadoEm > 5000u) ytLancadoEm = 0;
    if (ytLancadoEm && video_youtube_erro()[0]) {
      char porque[120];
      snprintf(porque, sizeof porque, "app refused: %s", video_youtube_erro());
      ytLancadoEm = 0;
      semTrailerAte = agora + 6000u;
      semTrailerMotivo(porque);
    }
    if (botaoTrailerPedido && (saindo || nivel != 0)) botaoTrailerPedido = 0;
    if (botaoTrailerPedido) {
      const char *u = trailerFonte(0, NULL);
      if (u) {
        botaoTrailerPedido = 0;
        trailerTentado = 1; trailerEtapa = 0; trailerPrazo = 0;
        trailerPedido(u);
      } else if (trailerSemFonteLogado || agora - botaoTrailerPedido >= 5000u) {
#ifndef __EMSCRIPTEN__
        // Neither Apple nor IMDb: the TMDB YouTube trailer, in the TV's
        // YouTube app (video_abrir_youtube). Waits for the sheet's videos
        // while they're still loading, inside the same 5 s.
        const CatItem *cy = cat_item(idx);
        const char *ytRes = NULL;
        int ytRespondeu = 0;
        // The page's own TMDB videos when the TMDB setting is on; else (or
        // when they list none) the app's own lookup (trailerytb.h).
        int temDaFicha = extras_n_trailers() > 0 && extras_trailer_yt(0)[0];
        if (!temDaFicha && cy && cy->imdb[0] && !extras_carregando()) {
          trailerytb_pedir(cy->imdb, cy->imdbFonte[0] ? 0 : cy->tmdb, ehSerie());
          ytRespondeu = trailerytb_estado(cy->imdb, &ytRes);
        }
        if (extras_carregando() && agora - botaoTrailerPedido < 5000u) {
          /* keep waiting */
        } else if (!temDaFicha && cy && cy->imdb[0] && !ytRespondeu &&
                   agora - botaoTrailerPedido < 12000u) {
          /* keep waiting for the YouTube lookup */
        } else if ((temDaFicha && video_abrir_youtube(extras_trailer_yt(0))) ||
                   (ytRes && ytRes[0] && video_abrir_youtube(ytRes))) {
          botaoTrailerPedido = 0;
          ytLancadoEm = agora ? agora : 1;
          trailer_fechar();
        } else
#endif
        { botaoTrailerPedido = 0;
          semTrailerAte = agora + 6000u;
#ifndef __EMSCRIPTEN__
          semTrailerMotivo(temDaFicha || (ytRes && ytRes[0]) ? "can't reach the YouTube app"
                           : trailerytb_motivo()[0] ? trailerytb_motivo() : "no answer");
#else
          semTrailerMotivo("n/a");
#endif
        }
      }
    }
    if (!trailer_aberto() && !trailerTentado && trailerDesde && topo &&
        agora - trailerDesde >= NV_TRAILER_ESPERA_MS &&
        ajustes_trailer_auto()) {
      int qual = 0;
      const char *u;
      fonteMuda = 1; u = trailerFonte(0, &qual); fonteMuda = 0;
      if (u) {
        GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
        trailerTentado = 1;
        trailer_abrir(u, tela, 0, 0);
#ifdef __EMSCRIPTEN__
        // The stage is the open SOURCE (TRF_*), so the deadline knows which one is
        // next in the setting's order (trailerfonte_depois).
        trailerEtapa = qual;
        trailerPrazo = agora + NV_TRAILER_PREPARA_MS;
#endif
      }
    }
#ifdef __EMSCRIPTEN__
    // THE DEADLINE. It played: the deadline dies (buffering after `playing` is not
    // a failure). It did not play in time, or the element errored
    // (trailer_atualizar already closed and marked trailer_falhou): logs and
    // moves on to the NEXT source in the setting's order that has a trailer — in
    // Automatic, Apple -> IMDb -> YouTube (embed error 153 arrives as -3 and
    // advances at once, #136); with a fixed source there is no next and the art
    // stays. Full screen does not enter here. trailerEtapa: 0 nothing, TRF_* the
    // open source, -1 exhausted.
    if (trailerEtapa > 0) {
      int venceu = trailer_aberto() && !trailer_cheia() && !trailer_tocando() &&
                   trailerPrazo && (Sint32)(agora - trailerPrazo) >= 0;
      int errou = !trailer_aberto() && trailer_falhou();
      if (trailer_aberto() && trailer_tocando()) trailerPrazo = 0;
      if ((venceu || errou) && topo) {
        // THE NEXT IN THE ORDER THAT HAS A TRAILER: Apple -> IMDb -> YouTube on
        // Samsung (#136). A source in the order with no trailer for the title is
        // skipped, it does not end the queue.
        int prox = trailerfonte_depois(trailerfonte_ajuste(), trailerfonte_tizen(), trailerEtapa);
        const char *seg = NULL;
        while (prox && !(seg = trailerUrlDaFonte(prox)))
          prox = trailerfonte_depois(trailerfonte_ajuste(), trailerfonte_tizen(), prox);
        printf("[trailer] detalhe: %s %d ms (%s, estado %d), %s%s\n",
               errou ? "erro em" : "sem playing em", NV_TRAILER_PREPARA_MS,
               trailerfonte_nome(trailerEtapa), trailer_estado(),
               seg ? "tenta " : "fica a arte", seg ? trailerfonte_nome(prox) : "");
        fflush(stdout);
        if (trailer_aberto()) trailer_fechar();
        if (seg) {
          GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
          trailer_abrir(seg, tela, 0, 0);
          trailerEtapa = prox;
          trailerPrazo = agora + NV_TRAILER_PREPARA_MS;
        } else { trailerEtapa = -1; trailerPrazo = 0; }
      } else if (!trailer_aberto() && !errou) {
        trailerEtapa = 0; trailerPrazo = 0;   // fechou por fim ou por navegacao
      }
    }
#endif
    { float alvo = (trailer_aberto() && trailer_tocando()) ? 1.0f : 0.0f;
      static int tocavaAntes;
      int toca = alvo > 0.5f && !trailer_cheia();
      // Rising edge: the trailer STARTED playing -> hides the block.
      if (toca && !tocavaAntes) trailerCopyOculta = 1;
      if (!toca) trailerCopyOculta = 0;
      tocavaAntes = toca;
      // Fade on the picture, not on "playing": during the sound swap the
      // plane is empty, so the backdrop comes back at once instead of black.
      if (trailer_trocando()) trailerFade = 0.0f;
      trailerFade = anim_mola(trailerFade, (trailer_aberto() && trailer_imagem()) ? 1.0f : 0.0f,
                              dt, NV_MOLA_SCROLL);
      trailerCopy = anim_mola(trailerCopy, trailerCopyOculta ? 1.0f : 0.0f, dt, NV_MOLA_SCROLL); }
  }
  // THE CATALOG SWAPPED: THE EPISODES WENT WITH IT, AND NOBODY RE-REQUESTED THEM.
  //
  // cat_definir_tudo zeroes the episode ranges on purpose — the indices changed
  // and an old range would point to another title. But whoever had a series
  // OPEN lost the whole section, and nothing rebuilt it: the request only goes
  // out in app.c when the page opens.
  //
  // MEASURED on the C9: "Os Aspones" publishes the 7 episodes at 13.4 s
  // (`[desc] ... 7 episodios publicados`), the discovery cycle ends with
  // `[desc] catalogo montado com 292 titulos`, and from there on the section
  // vanishes — the D-pad jumps from "Temporadas" straight to the tabs, because
  // a section with zero columns is impassable (focus.c). For whoever is looking,
  // a series page simply has nowhere to see the episodes.
  //
  // Re-requesting is cheap: the meta is already in the disk cache
  // (metaCacheObter), so this does not go back to the network. And
  // desc_episodios leaves on its own if the range already exists.
  { const CatItem *ci = cat_item(idx);
    if (ci && ehSerie() != extrasSerie) {
      extrasSerie = ehSerie();
      extras_pedir(cat_id_fonte(ci), extrasSerie,
                   ci->imdbFonte[0] ? 0 : ci->tmdb);
    } }
  { unsigned rev = cat_revisao();
    if (rev != revistaVista) {
      revistaVista = rev;
      if (ehSerie() && cat_n_episodios(idx) < 1) {
        const CatItem *ci = cat_item(idx);
        desc_episodios(idx, ci ? (seriealias_monster_card_temporada(ci) ? 1 :
                                  ci->temporadaFonte > 0 ? ci->temporadaFonte :
                                  ci->temporada) : 0);
      }
    } }
  sincronizarColunas();
  ancorarNoAlvo();
  // Releases the episode request that was kept because it arrived with another
  // load in flight.
  desc_episodios_pendente();

  // SEASON SWITCH BY FOCUS MOVEMENT, not by OK.
  //
  // The seasons row is a SELECTOR in the reference: moving with the directional
  // pad already switches the episode list. Here the switch only happened inside
  // OK, and the owner, passing over the pills, saw the list NOT change — which
  // he described as "demora para atualizar quando troca de temporada". It was
  // not slow: it was not happening.
  //
  // With a REST period, for the same reason as the hero (NV_HERO_REPOUSO_MS):
  // sweeping four seasons end to end would fire four queries of which only the
  // last matters. It waits for the focus to stop and only then switches.
  // WITHOUT REST, and the rest period left together with its reason. It existed
  // so as not to fire four queries when sweeping four tabs end to end; today
  // switching tabs queries nothing, it only changes which episodes the row
  // shows. Waiting half a second to switch a VIEW is the very "demora ao trocar
  // de temporada" that the rest period was trying to avoid.
  if (nivel >= 1 && foco.fileira == SEC_TEMPORADAS) {
    if (foco.coluna != temporada) {
      temporada = foco.coluna;
      irParaTemporada(temporada, 0);
    }
  } else if (foco.fileira == SEC_EPISODIOS) {
    // Walking through the episodes moves the anchor along: going back to the
    // tabs, the row does not jump back to the episode where the tab left it.
    epAncora = foco.coluna;
    { const CatEp *ep = cat_episodio(idx, epAbsoluto(foco.coluna));
      if (ep) { comEpT = ep->temporada; comEpE = ep->episodio; } }
  }

  // COMMENTS SELECTOR: the source switches on OK, NOT on passing the focus.
  //
  // It used to switch on passing (#78, Owlphibia: "the TV Show option not being
  // able to scroll through"): the pills and the cards are ONE row, so reaching
  // the series' cards forced crossing the "Episódio" pill — which already
  // switched the source on the way. The series' cards were unreachable. Worse:
  // `comentEp = foco.coluna` also ran on the cards (column 2, 3...) and any
  // non-zero value reads as "episode".
  //
  // The episode request keeps going out every frame in which the source is the
  // episode's: it is cheap (the module leaves at once when it already has that
  // S/E) and it follows the episode in focus on the row up there with no
  // "changed" edge.
  if (nivel >= 1 && foco.fileira == SEC_COMENTARIOS && ehSerie()) {
    if (comentEp) {
      const CatItem *ci = cat_item(idx);
      int t = 0, ep = 0;
      if (ci && episodioDosComentarios(&t, &ep) && t > 0 && ep > 0)
        extras_pedir_comentarios_ep(ci->imdb, t, ep);
    }
  }

  // THE TWO ON-DEMAND REQUESTS. See the note at audAberta: they go out when the
  // FOCUS ENTERS the section, never at page opening.
  //
  // Repeating is cheap on purpose — both modules leave at once when they are
  // already on the same title (and on the same season, in the audience's
  // case) —, so calling every frame while the focus is here is the simplest way
  // of not needing a "just entered" edge that gets it wrong when the catalog
  // rebuilds.
  if (nivel >= 1 && EH_AUD(foco.fileira)) {
    // THE RATINGS ARE ALREADY IN HAND. They come from the same
    // `seasons?extended=episodes,full` that draws the pills of the "Avaliações"
    // tab; the arc costs no request.
    abrirAudiencia();
    // The episode highlighted in panel 3 is the focused COLUMN — and only on the
    // fingerprint band, which is the only one with a column per episode. On the
    // other two the column is always 0 and touching the selection because of it
    // would erase the chosen episode every time the focus passed over them.
    if (foco.fileira == SEC_AUD_DIGITAL) serieaud_selecionar(foco.coluna);
  } else if (audAberta) abrirAudiencia();   // keeps the arc's ratings fresh (IMDb)
  // SWITCHING SEASON UP THERE TOUCHES TWO THINGS DOWN HERE.
  //
  // 1. CLOSES the audience back to the header. The module keeps one season at a
  //    time; without this the bands would keep drawing the charts of the
  //    PREVIOUS season under the new one's title — a chart with the right look
  //    and the numbers of something else, which is the defect serieaud.h says to
  //    avoid above all others.
  //
  // 2. TAKES ALONG the pill grid of the "Avaliações" tab (`ratTemp`). It has its
  //    OWN season selector, which was always born on the first one and never
  //    listened to the pills at the top of the page. This went unnoticed while
  //    it was the only thing in the tab; with the charts right below it they
  //    became two readings of the same season, side by side, disagreeing —
  //    visible in the capture as "T1" lit on the grid and "E1..E13 of T2" in the
  //    arc. The top pills are the PAGE's choice; whoever is inside the tab stays
  //    free to peek at another season with left/right.
  //
  // AND THE RECONCILIATION CANNOT DEPEND ONLY ON THE SWITCH. The
  // `agoraT != audTempVista` fires once, on the page's first frame — and at that
  // instant the Trakt list almost always HAS NOT ARRIVED YET
  // (extras_n_temporadas() = 0), so audTemp() returns -1, ratTemp stays at 0
  // and, since the season number no longer changes, the reconciliation never
  // runs again. With a series whose Trakt list starts at "Especiais" (season 0)
  // — or that simply has no S1 —, index 0 points to another season, and the grid
  // goes back to disagreeing with the pills exactly as before the fix above. The
  // capture hid this because the extras stub answers on frame zero; the network
  // does not.
  //
  // `ratSinc` marks that the reconciliation did happen with data in hand.
  // Whoever enters the tab and moves with left/right stays free: that writes
  // ratTemp without touching this mark, and it is only re-armed when the PAGE
  // switches season.
  if (ehSerie()) {
    int agoraT = temporadaEm(temporada);
    if (agoraT != audTempVista) {
      audTempVista = agoraT;
      if (audTempAberta != agoraT) audAberta = 0;
      ratSinc = 0;
    }
    if (!ratSinc) {
      int t = audTemp();
      if (t >= 0) { ratTemp = t; ratSinc = 1; }
    }
  }
  if (nivel >= 1 && foco.fileira == SEC_FRASES) {
    const CatItem *ci = cat_item(idx);
    if (ci && ci->imdb[0]) { seriefrases_abrir(ci->imdb); frasesAberta = 1; }
  }

  // AFTER sincronizarColunas, not before: the stacking asks secaoN who has
  // content, and secaoN looks at data arriving from the network. Recalculating
  // with the previous frame's count would leave the layout one frame behind —
  // visible as a jerk when the cast or the trailers arrive.
  recalcularLayout();
  t  = anim_mola(t,  saindo ? 0.0f : 1.0f, dt, NV_MOLA_TELA);
  // Its own stiffness: the web takes 0.8s to fade the backdrop (cubic-bezier
  // .4,0,.2,1), and NV_MOLA_TELA's spring settles in ~330ms.
  pg = anim_mola(pg, nivel >= 1 ? 1.0f : 0.0f, dt, NV_MOLA_PAGINA);
  if (saindo && t < 0.02f) {
    // The TMDB thread may swap or clear the logo in the catalog while the detail
    // shows logoFixo; on returning, the hero read the new catalog (empty or
    // FALHOU) and fell back on the written name. Restores the path that worked
    // at opening.
    if (logoCatalogoFixo[0] && idxImdb[0]) {
      int i = cat_indice_por_imdb(idxImdb);
      if (i >= 0) {
        const CatItem *c = cat_item(i);
        int ruim = !c || !c->logo[0];
        if (!ruim) {
          const char *u = artehero_url_logo(c->logo);
          ruim = !u || tex_falhou(u);
        }
        if (ruim && c) {
          CatItem e = *c;
          snprintf(e.logo, sizeof e.logo, "%s", logoCatalogoFixo);
          cat_atualizar_item(i, &e);
        }
      }
    }
    aberto = 0; saindo = 0; t = 0.0f; trailer_fechar(); return;
  }

  for (int i = 0; i < DET_NBTN_ANIM; i++) {
    float alvo = (nivel == 0 && botao == i) ? 1.0f : 0.0f;
    focoBtnA[i] = anim_mola(focoBtnA[i], alvo, dt,
                            alvo > focoBtnA[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  // 1.6: the tab under the focus IS the chosen tab (no OK needed), like the
  // TV apps this page is modelled on; the content below swaps with the
  // underline's spring.
  if (ajustes_estilo16() && nivel >= 1 && foco.fileira == SEC_ABAS_INFO &&
      foco.coluna >= 0 && foco.coluna < secaoN(SEC_ABAS_INFO))
    abaInfo = foco.coluna;
  for (int r = 0; r < N_SECOES && r < 16; r++) {
    float alvo = (nivel >= 1 && foco.fileira != r) ? 0.0f : 1.0f;
    linhaFocoA[r] = anim_mola(linhaFocoA[r], alvo, dt, NV_MOLA_FOCO);
  }
  { for (int k = 0; k < 8; k++)
      abaSelA[k] = anim_mola(abaSelA[k], k == abaInfo ? 1.0f : 0.0f, dt, NV_MOLA_FOCO);
  }
  for (int r = 0; r < N_SECOES; r++)
    for (int c = 0; c < secaoN(r) && c < N_ITENS; c++) {
      float alvo = (nivel >= 1 && focus_indice(&foco, r, c)) ? 1.0f : 0.0f;
      animFoco[r][c] = anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
    }

  // --- HORIZONTAL scroll of the focused row ----------------------------------
  // Two rules, both from the web source (`getHorizontalTrackScrollLeft`): the
  // episode row SNAPS the focused card to the left margin; the others only
  // scroll as much as needed, with 24px of slack at the edges.
  { int r = foco.fileira;
    if (r >= 0 && r < N_SECOES && secaoN(r) > 0) {
      float x = xItem(r, foco.coluna) - NV_DETP_X;
      float w = larguraItem(r, foco.coluna);
      float vista = NV_TELA_W - NV_DETP_X * 2;
      float alvo = scrollSec[r];
      if (r == SEC_EPISODIOS) alvo = x;
      else {
        // Focused pill: the row goes back to the start. The pills do not scroll
        // together with the cards (they sit on their own fixed line), so leaving
        // an old card's scroll hanging would hide the first card as soon as the
        // focus went up to the selector.
        if (r == SEC_COMENTARIOS && foco.coluna < nPilulasCom()) alvo = 0.0f;
        // The two panel sections NEVER scroll horizontally: the column is a
        // position INSIDE a drawing of fixed width, not an item that can leave
        // the screen. Without this line the general rule below pushed the whole
        // section 24 px to the left as soon as the focus left column 0.
        else if (EH_AUD(r) || r == SEC_FRASES) alvo = 0.0f;
        else if (foco.coluna == 0) alvo = 0.0f;
        else if (x + w > alvo + vista - 24.0f) alvo = x + w - vista + 24.0f;
        else if (x < alvo + 24.0f)             alvo = x - 24.0f;
      }
      if (alvo < 0.0f) alvo = 0.0f;
      scrollSec[r] = anim_mola2(&velSec[r], scrollSec[r], alvo, dt, NV_MOLA2_SCROLL);
    }
    // The episode row scrolls BEHIND the season tab even without the focus: it
    // is what gives the selector the visual response it lost when it stopped
    // dragging the focus along.
    if (r != SEC_EPISODIOS && secaoN(SEC_EPISODIOS) > 0 &&
        epAncora < foco.nColunas[SEC_EPISODIOS]) {
      float ax = xItem(SEC_EPISODIOS, epAncora) - NV_DETP_X;
      if (ax < 0.0f) ax = 0.0f;
      scrollSec[SEC_EPISODIOS] = anim_mola2(&velSec[SEC_EPISODIOS],
                                            scrollSec[SEC_EPISODIOS], ax, dt,
                                            NV_MOLA2_SCROLL);
    } }

  // --- VERTICAL scroll ------------------------------------------------------
  // The top of the focused group goes to 33% of the usable height (40% on the
  // tabs). It is the web's rule, not a "scroll as needed": verified on the four
  // groups.
  float alvoY = 0.0f;
  if (nivel >= 1 && foco.fileira >= 0 && foco.fileira < N_SECOES) {
    // Aims at the top of the CONTENT (the rail), not the group's: the section
    // header stays above and comes onto the screen along, for free. It is what
    // focusInList does on the web — `target.closest(".movie-cast-track, ...")`.
    float maxY = docFim - NV_TELA_H;
    alvoY = conteudoSec[foco.fileira] - NV_TELA_H * alvoSec[foco.fileira];
    // THE QUOTES ARE A TALL LIST INSIDE A SINGLE ROW, and this page's scroll only
    // knows how to aim at the TOP of the focused row. With six quotes the panel
    // goes past the screen height and the last ones would stay below the fold,
    // chosen by the D-pad and invisible — the same defect that forced the
    // audience to become three rows, which here cannot be solved the same way
    // because the quotes are a list, not three blocks with their own names.
    //
    // So the row PANS: the target slides from the top to the end of the panel as
    // the choice goes down. Proportional, and not per quote, because each one's
    // height depends on how many lines the line of dialogue took and the only
    // number the module returns is the TOTAL.
    if (foco.fileira == SEC_FRASES && seriefrases_n() > 1) {
      float sobra = frasesAlt - NV_TELA_H * 0.62f;
      if (sobra > 0.0f)
        alvoY += sobra * (float)seriefrases_selecionado()
                       / (float)(seriefrases_n() - 1);
    }
    if (alvoY > maxY) alvoY = maxY;
    if (alvoY < 0.0f) alvoY = 0.0f;
  }
  scrollY = anim_mola2(&velY, scrollY, alvoY, dt, NV_MOLA2_SCROLL);
}

// ---------------------------------------------------------------------------
// HERO
// ---------------------------------------------------------------------------
// Nothing here is an overlay on a card: the screen is full-bleed, the column
// starts at x=72 and the stack is anchored at the BOTTOM (`.detail-hero-section`
// is a flex column with `justify-content: flex-end`). Stacking from top to
// bottom makes the whole block go up and down according to the synopsis size;
// on the web it is pinned to the bottom and only the top moves.

// FOCUS COLOR of the hero buttons: the highlight color from Settings, and the
// ink of the text/glyph on top of it — dark on a light highlight, white on a
// dark one (Rec.709 luminance, the same step as the comment pills). The owner
// (20/09/2026): "nenhum botao ta ficando com a cor do accent; o texto tem que
// ser branco ou preto dependendo da cor". The buttons were pinned to
// #f5f5f5/#111, and layout.h's rule (focus = fill in the highlight color) did
// not reach here.
static float tintaBotao;   // ink of the primary's label, decided together with the background
static float focoAcento(float *r, float *g, float *b) {
  return ajustes_acento_tinta(r, g, b);
}

// DIFFUSE GLOW BEHIND THE FOCUSED BUTTON: the side menu pill's light
// (21/09/2026) — GFX_SOMBRA in the highlight color with 0.9x the height of
// spread and alpha 0.35. Only the focused button has it, so it is one blotch
// per screen; for Play it is ~0.07 of a screen of fill, far from changing the
// page's budget.
static void luzFoco(GfxRect r, float a) {
  // The light from the button table (botoes.h), so it is the SAME as the poster
  // menu's and the cards' — Play has no light of its own.
  botao_luz(r, 1.0f, a);
}

static void desenhaBotao(GfxRect r, const char *rot, int icone, int focado, float a) {
  // FOCUS IS SIZE, NOT A RING.
  //
  // There used to be two focus marks stacked here and both failed on the
  // primary button: first a gfx_cor 8px bigger — which FILLS, it does not
  // outline — and right after it the GFX_ANEL. On a button that is already
  // white the filled pill merges with it and the result is a white button 8px
  // bigger, which does not read as "selected" but as "the button changed
  // shape". That was the reported defect.
  //
  // The device solves it with scale: the focused item grows with its center
  // fixed, the factors are in NV_DETW2_FOCO_*, and there is no ring in any
  // capture. On the circular one the scale comes with the color inversion,
  // which already existed.
  int circular = (rot == NULL);
  { float k = btnEscalaF >= 0.0f ? btnEscalaF : (focado ? 1.0f : 0.0f);
    float sx = 1.0f + ((circular ? NV_DETW2_FOCO_SY : NV_DETW2_FOCO_SX) - 1.0f) * k;
    float sy = 1.0f + (NV_DETW2_FOCO_SY - 1.0f) * k;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= sx; r.h *= sy;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
  }
  if (circular) {
    float ic;
    // THE SKIN IS THE TABLE'S (botoes.h, 21/09/2026): rest 0.14/0.15/0.17 and
    // not #222, focus highlight + ink + light. The size (scale on focus) and the
    // glyph still come from here.
    if (focado) { float fr, fg, fb; ic = focoAcento(&fr, &fg, &fb);
                  luzFoco(r, a);
                  gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a); }
    // 1.6 glass at rest: frosted veil + thin rim over the art (botoes.c).
    else { ic = 1.0f; gfx_cor(r, NV_RAIO_PILL, 0.80f, 0.82f, 0.88f, 0.26f * a);
           gfx_anel(r, NV_RAIO_PILL, 1.5f, 1, 1, 1, 0.24f * a); }
    // The three web glyphs: library (+), watched (eye) and trailer (YouTube
    // plate). They are SVG there and do not exist in the embedded family, so
    // they come from the shader — see GFX_OLHO and GFX_FONTES. Before they were
    // "+" and two "...", which did not say what the buttons did.
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    // REAL ICONS, from art/icones (SVG of the web app rasterized). Before, each
    // glyph was hand-drawn in the shader — a "+" of two rectangles, an eye of
    // two discs, three bars — and each was an approximation of the original.
    // Now it is the file, and the color comes from here through GFX_MARCA.
    //
    // Glyph/circle proportion MEASURED on the device: the "+" measures 32 inside
    // the 96 circle at rest and 36 inside the 110 one focused — 0.333 in both.
    // It was 0.45, from a loose capture, and the glyph almost touched the
    // border. It comes from `r` (already scaled) so the icon grows along with
    // the button.
    float g = r.w * NV_DETW2_CIRC_GLIFO;
    GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
    if (icone == 1) {
      // The list button swaps the + for a check when the title is already saved;
      // the eye is reserved for the separate watched control right next to it.
      // The state comes from ci->naLista, updated by the same flow as the button.
      const CatItem *ci = cat_item(idx);
      gfx_icone(ig, (ci && ci->naLista) ? "check" : "mais", ic, ic, ic, a);
    } else if (icone == 2) {
      // WATCHED: open eye when already seen, crossed-out eye when not. Before, the
      // icon was always the same and said no state at all — it was just
      // decoration that the owner could not read ("avisar o que foi visto").
      gfx_icone(ig, cat_item_visto(cat_item(idx)) ? "visto" : "naovisto", ic, ic, ic, a);
    } else if (icone == ACAO_TRAILER) {
      gfx_icone(ig, "trailer", ic, ic, ic, a);
    } else if (icone == ACAO_SOM) {
      // Lucide volume-2 / volume-x (deploy/app/art/icones/lucide-player).
      gfx_icone(ig, trailer_som() ? "plr_volume-2" : "plr_volume-x", ic, ic, ic, a);
    } else if (icone == ACAO_SORTEIO) {
      // Lucide "shuffle" (deploy/app/art/icones/lucide/shuffle.svg).
      gfx_icone(ig, "aleatorio", ic, ic, ic, a);
    } else if (icone == ACAO_ARTE) {
      // FRAME WITH A MOUNTAIN: the universal "image" glyph. PNG from
      // deploy/app/art/icones like its neighbors; arte.svg describes the drawing.
      gfx_icone(ig, "arte", ic, ic, ic, a);
    } else if (icone == ACAO_RECOMENDAR) {
      // PAPER PLANE — the same vocabulary as its neighbors: a PNG from
      // deploy/app/art/icones with the shape in the alpha, drawn with GFX_MARCA
      // and colored from here. It is not a font glyph and not a shape assembled
      // in the shader: the owner already rejected the hand-drawn ones ("usa SVG
      // reais", see gfx.h).
      gfx_icone(ig, "recomendar", ic, ic, ic, a);
    } else {
      gfx_icone(ig, "fontes", ic, ic, ic, a);
    }
    return;
  }
  // Primary: white with black text in BOTH states. Checked in the two device
  // captures — the center measures (255,255,255) focused and at rest, and what
  // changes between them is only the size (321x94 -> 357.6x107.8), already
  // applied to `r` up above.
  // CLEAN WHITE PILL. Here the WHOLE button was the progress bar: the part left
  // to watch received a 30% black veil, clipped at the progress point. The
  // intent was good and the clipping was right, but the result read as a
  // DISABLED BUTTON — a white pill with two thirds dimmed looks like an
  // inactive control, not "16% watched". That is what the owner saw: "esse
  // retomar ta muito feio, nem parece o mesmo app".
  //
  // The reference does not do this: the button is clean white and the progress
  // lives in the TEXT LINE right above, which this file already draws
  // ("Retomada disponivel  16%  Episodio T2E1"). The veil was redundant besides
  // being ugly — it said with ink what the line already says in words.
  // At rest white with black ink (the reference); in FOCUS the highlight color
  // with the ink that contrasts with it (focoAcento).
  // THE SKIN IS THE TABLE'S (botoes.h, 21/09/2026): the primary at rest is the
  // 0.14/0.15/0.17 surface with 235 text, and not the web reference's white
  // pill — white at rest and white in focus (default theme) were the same
  // button in two sizes, and Play fought with the focused button.
  { float tinta = 235.0f / 255.0f, fr = 0.14f, fg = 0.15f, fb = 0.17f;
    if (focado) { tinta = focoAcento(&fr, &fg, &fb); luzFoco(r, a); }
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a);
    tintaBotao = tinta; }

  // 28x30 triangle and 21 gap to the label's ink, measured on the device
  // (x=150..177 and label at 200, inside the 96..417 pill).
  //
  // The icon+label group is CENTERED in the pill instead of anchored to the left
  // padding: focused, the pill grows and the label does not — SDL_ttf rasterizes
  // at a fixed size and there is no 28pt style in text.c's table, which is
  // another agent's file. Anchored left, the text would be visibly off-center in
  // the focused state; centered, the slack is equal on both sides.
  { float s = r.h / NV_DETW2_BTN_H;
    float iw = NV_DETW2_BTN_ICONE_W * s, ih = NV_DETW2_BTN_ICONE_H * s;
    int c = (int)(tintaBotao * 255.0f + 0.5f);
    TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, c, c, c, 255);
    float grupo = iw + NV_DETW2_BTN_GAPI * s + l.w;
    float x = r.x + (r.w - grupo) * 0.5f;
    GfxRect tri = { x, r.y + (r.h - ih) * 0.5f, iw, ih };
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, tintaBotao, tintaBotao, tintaBotao, a);
    txt_desenhar_alpha(l, x + iw + NV_DETW2_BTN_GAPI * s,
                       r.y + (r.h - l.h) * 0.5f, a); }
}

// 1.6: THE CIRCULARS SAY WHAT THEY DO. With the focus on one of them, its name
// and state take the place of the resume line right above the row (the only
// spot with room, see desenhaLembrete), crossfaded on the same spring as the
// button so the line never flips. The reminder keeps its own longer caption.
static const char *rotuloCircular(int acao) {
  const CatItem *ci = cat_item(idx);
  switch (acao) {
    case ACAO_LISTA:      return (ci && ci->naLista) ? "Na Minha lista · OK para remover"
                                                     : "Adicionar à Minha lista";
    case ACAO_ASSISTIDO:  return cat_item_visto(ci) ? "Assistido · OK para desmarcar"
                                                    : "Marcar como assistido";
    case ACAO_FONTES:     return "Escolher a fonte";
    case ACAO_RECOMENDAR: return "Recomendar";
    case ACAO_ARTE:       return "Trocar a arte";
    case ACAO_TRAILER:    return "Ver trailer";
    case ACAO_SORTEIO:    return "Episódio aleatório";
    case ACAO_SOM:        return trailer_som() ? "Desligar o som do trailer"
                                               : "Ligar o som do trailer";
    default:              return NULL;
  }
}

static void desenhaBotaoF(GfxRect r, const char *rot, int icone, float f, float a) {
  btnEscalaF = f;
  if (f < 0.999f) desenhaBotao(r, rot, icone, 0, a);
  if (f > 0.001f) desenhaBotao(r, rot, icone, 1, a * f);
  btnEscalaF = -1.0f;
}

// Secondary button ("Play from beginning"): botao_pilula from the button table
// (botoes.h), fed the eased focus. Its width still comes from
// `text + 2 x 34` (larguraSecundario).

// Width of the primary button: padding 54 + icon 28 + gap 21 + text. The
// calculation is the device's and closes on the measure: with "Assistir T1:E1"
// (ink 162) it gives 319 against the 321 read in the capture. A bigger label
// grows the pill instead of overflowing under the text.
static float larguraPrimario(const char *rot) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, 0, 0, 0, 255);
  return NV_DETW2_BTN_PADX * 2 + NV_DETW2_BTN_ICONE_W + NV_DETW2_BTN_GAPI + l.w;
}
static float larguraSecundario(const char *rot) {
  TxtLinha l = txt_linha(TXT_DET_BOTAO, rot, 255, 255, 255, 255);
  return NV_DETW_BTN2_PADX * 2 + l.w;
}

// THE REMINDER BUTTON — just the clock, and green when armed.
//
// It was a pill with the alarm clock and the label "Lembrar-me" / "Lembrete
// ativo". The owner looked at the capture and asked for the opposite: "aqui ser
// so o relogio e quando tiver ativo ele ficar um verdinho bonito". So it became
// a CIRCLE of the same diameter as its neighbors (96, NV_DETW2_CIRC) — the
// action row has a single grammar, and a button of its own shape there reads as
// a piece from another app.
//
// THREE SURFACE STATES, and none of them depends on color alone:
//   off, at rest      #222 circle and light clock, still, no waves
//   ON,  at rest      EMERALD circle and dark clock, shaking, with the sound
//                     waves beside it
//   in focus          filled light circle and dark clock, the same rule as the
//                     other circulars (see desenhaBotao: the device marks focus
//                     by SCALE plus color inversion, and not by a ring)
// Whoever does not tell green from gray reads the state by the WAVES and the
// shaking, which only exist with the reminder on. On a TV at three meters this
// redundancy is not a formality: green and gray have almost the same luminance
// for someone who sees little color, and then the only difference left is the
// shape.
//
// THE GREEN IS THE EMERALD #66bb6a FROM THE ACCENT PALETTE, not a new green —
// the same rule the Social badge already follows. See agendaui_cor_lembrete: on
// the focus's light surface it comes in darkened, because full strength would
// give 2.2:1 and vanish.
//
// THE BUTTON'S NAME. This app has no screen-reader channel (there is no TTS, no
// voice guidance), and ALL of its circulars — more, watched, sources,
// recommend — are mute: that is what turned up looking for "how the other icons
// name themselves". Instead of repeating that, the name went out on the STATE
// LINE right above the row, which with the button in focus starts saying the
// name and state. It is the only place with measured room: the hero grid comes
// from the device and a caption under the circle would touch the support line
// at 4px.
// THE GLYPH USES THE ROW'S MEASURE, 0.333, and no longer its own 0.42.
//
// The 0.42 existed because the old alarm clock, outline only, looked smaller
// than the solid "+" beside it. The math showed the compensation went the wrong
// way: with the old icon (4762 px of ink in the 128 file, against 2923 for the
// cloud and 3582 for the plane), 0.42 put 472 px2 of ink inside the 96 circle,
// against 182 for the cloud and 223 for the plane. The button was not small, it
// was shouting. With the new drawing (4054 px, see lembrete.svg) the same 0.333
// as its neighbors gives 253 px2 — inside their range, which goes from 118
// ("+") to 316 (eye). One number less, and what is left is what the row already
// used.
static void desenhaLembrete(GfxRect r, int ligado, int focado, float a) {
  float cr, cg, cb, g;
  int claro = focado || ligado;
  { float k = btnEscalaF >= 0.0f ? btnEscalaF : (focado ? 1.0f : 0.0f);
    float e = 1.0f + (NV_DETW2_FOCO_SY - 1.0f) * k;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= e; r.h *= e;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
  }
  if (focado) {
    // Highlight color, like the neighbors. `claro` now says whether the SURFACE
    // is light — it is from that that agendaui_cor_lembrete picks the darkened
    // green or the full one; with no reminder armed the glyph is the contrast
    // ink.
    float fr, fg, fb, t = focoAcento(&fr, &fg, &fb);
    luzFoco(r, a);
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a);
    claro = t < 0.5f;
    // Glyph in the ink that contrasts with the highlight, armed or not: the
    // state goes through the waves and the shaking, not through color.
    cr = cg = cb = t; goto glifo;
  } else if (ligado) {
    // ARMED WITHOUT FOCUS: FULL disc in the highlight color, no outline, glyph in
    // the contrast ink — the same as focus, only at the rest size. The thin
    // white ring that was here one day "ficou feio" (owner, 21/09/2026), and the
    // previous green disc did not talk to any color on the screen. The alarm
    // clock's waves and shaking keep saying the state.
    float fr, fg, fb, t = focoAcento(&fr, &fg, &fb);
    gfx_cor(r, NV_RAIO_PILL, fr, fg, fb, a);
    cr = cg = cb = t;
    goto glifo;
  } else gfx_cor(r, NV_RAIO_PILL, 0.133f, 0.133f, 0.133f, a);
  agendaui_cor_lembrete(ligado, claro, &cr, &cg, &cb);
glifo:
  g = r.w * NV_DETW2_CIRC_GLIFO;
  { GfxRect ic = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
    agendaui_despertador(ic, ligado, cr, cg, cb, a, SDL_GetTicks(), lembreteEm); }
}

static void desenhaLembreteF(GfxRect r, int ligado, float f, float a) {
  btnEscalaF = f;
  if (f < 0.999f) desenhaLembrete(r, ligado, 0, a);
  if (f > 0.001f) desenhaLembrete(r, ligado, 1, a * f);
  btnEscalaF = -1.0f;
}

// "2025-07-14" -> "14 Jul 2025" (European order, short month). Leaves `dst`
// alone when `iso` is not a full date.
static void dataCompacta(const char *iso, char *dst, size_t n) {
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  int y, m, d;
  if (!iso || strlen(iso) < 10 || sscanf(iso, "%4d-%2d-%2d", &y, &m, &d) != 3) return;
  if (m < 1 || m > 12 || d < 1 || d > 31) return;
  snprintf(dst, n, "%d %s %d", d, ajustes_idioma_ingles() ? EN[m - 1] : PT[m - 1], y);
}

// Loose year from the `meta` field ("2025 · 1 h 54 min" -> "2025" and "1 h 54 min").
static void partirMeta(const char *meta, char *ano, size_t na, char *resto, size_t nr) {
  ano[0] = 0; resto[0] = 0;
  if (!meta || !meta[0]) return;
  const char *sep = strstr(meta, "\xc2\xb7");        // U+00B7
  if (!sep) { snprintf(ano, na, "%s", meta); return; }
  size_t n = (size_t)(sep - meta);
  while (n && (meta[n-1] == ' ')) n--;
  if (n >= na) n = na - 1;
  memcpy(ano, meta, n); ano[n] = 0;
  const char *r = sep + 2;
  while (*r == ' ') r++;
  snprintf(resto, nr, "%s", r);
}

// IMDb badge: 60x30, radius 4, yellow #f6c700 with black "IMDb" inside; the
// rating comes 8px later, in rgb(179,179,179) — the SAME color as the rest of
// the line, and not white. Measured in the two device captures (badge at
// x=628..687 on the series and 714..773 on the movie, always y=938..967).
//
// It is NOT the 109x60 this file carried from the web: there the logo is 60
// TALL and here the whole badge is 30. With the web's value the badge was twice
// the size of the line it lives on.
//
// The mark is still DRAWN (rectangle + text) and not rasterized from the SVG:
// the app does not bundle SVG and the file does not get in without reinstalling
// the ipk. It is the only point of the badge that is not 1:1.
//
// The rating comes out with a decimal COMMA ("7,8"), as in the reference — C's
// "%.1f" writes a point and the whole line is in Portuguese.
static float desenhaSeloImdb(float x, float yCentro, int nota, float a) {
  if (nota <= 0) return 0.0f;
  return badge_imdb(x, yCentro - BADGE_H * 0.5f, nota, 0, a);
}

// OUTLINE badge of the second meta line. It carries TWO things inside the same
// box — age rating and production status —, separated by a vertical bar:
// "TV-MA | RENOVADA" on the series, "R | LANÇADO" on the movie. The rating
// comes out in rgb(179,179,179) and the status in WHITE, which makes the eye
// read first what matters.
//
// Before they were two loose things on the line and the outline was faked with
// a solid rectangle 1px bigger underneath — which only works on a flat
// background. Here it is GFX_ANEL, which draws a real outline and lets the art
// show through the middle, as on the device.
//
// `dir` can be NULL: without a status the badge has only the rating and NO
// divider. There is no fallback value — the CatItem has no status field, and
// stamping "LANÇADO" on everything would be invented data, which already cost
// dearly here.
static float desenhaSeloMeta(float x, float y, const char *esq, const char *dir,
                             float a) {
  if (!dir || !dir[0]) {
    // An isolated rating is a badge, not an outline of another height. The
    // composite case (rating + status) keeps its own divider.
    return badge_desenhar(x, y + (NV_DETW2_SELO_H - BADGE_H) * 0.5f, esq,
                          BADGE_NEUTRO, a);
  }
  TxtLinha le = txt_linha(TXT_COND_DET_META2, esq, 179, 179, 179, 255);
  TxtLinha ld = { 0, 0, 0 };
  float w = NV_DETW2_SELO_PADX * 2 + le.w;
  if (dir && dir[0]) {
    ld = txt_linha(TXT_COND_DET_META2, dir, 255, 255, 255, 255);
    w += NV_DETW2_DIV_PAD * 2 + NV_DETW2_DIV_W + ld.w;
  }
  GfxRect caixa = { x, y, w, NV_DETW2_SELO_H };
  gfx_rect(caixa, 0, GFX_ANEL, 0, NV_DETW2_SELO_BORDA / NV_DETW2_SELO_H, 0,
           NV_DETW2_SELO_R / NV_DETW2_SELO_H, 0.42f, 0.42f, 0.42f, a);
  float cx = x + NV_DETW2_SELO_PADX;
  float cy = y + NV_DETW2_SELO_H * 0.5f;
  txt_desenhar_alpha(le, cx, cy - le.h * 0.5f, a);
  cx += le.w;
  if (dir && dir[0]) {
    GfxRect bar = { cx + NV_DETW2_DIV_PAD, cy - NV_DETW2_DIV_H * 0.5f,
                    NV_DETW2_DIV_W, NV_DETW2_DIV_H };
    gfx_cor(bar, 0.0f, 0.42f, 0.42f, 0.42f, a);
    cx += NV_DETW2_DIV_PAD * 2 + NV_DETW2_DIV_W;
    txt_desenhar_alpha(ld, cx, cy - ld.h * 0.5f, a);
  }
  return w;
}

// Separator dot: a disc of 6, and not the web's 1x14 little bar. There are two
// uses with the SAME shape and different colors, and the color difference is
// what groups the line: between genres it is rgb(179,179,179) (the color of the
// text itself, because there it is a "•" of the sentence) and between GROUPS it
// is rgb(128,128,128), more muted.
static void desenhaPonto(float x, float yCentro, float lum, float a) {
  GfxRect pt = { x, yCentro - NV_DETW2_PONTO_D * 0.5f,
                 NV_DETW2_PONTO_D, NV_DETW2_PONTO_D };
  gfx_cor(pt, 0.5f, lum, lum, lum, a);
}

// THE LOGO ALONE, in the bottom-left corner, as the other app does while the
// trailer plays: half the size of the hero's logo, base 96 px from the bottom.
static void logoCinema(float a) {
  const char *arqLogo = logoDe(idx);
  GLuint texLogo = arqLogo ? tex_obter_larg_qualquer(arqLogo, NV_DETW_LOGO_MAXW) : 0;
  float baseY = NV_TELA_H - 96.0f;
  if (a <= 0.005f) return;
  if (texLogo) {
    float asp = tex_aspecto(arqLogo);
    float h, w;
    if (asp <= 0.0f) asp = 2.5f;
    h = NV_DETW_LOGO_H * 0.62f; w = h * asp;
    if (w > NV_DETW_LOGO_MAXW * 0.5f) { w = NV_DETW_LOGO_MAXW * 0.5f; h = w / asp; }
    gfx_tex_aspect_atual = 0.0f;
    { GfxModo m = tex_marca_escura(arqLogo) ? GFX_MARCA : GFX_TEXTO;
      gfx_rect((GfxRect){ NV_DETW2_X, baseY - h, w, h }, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
  } else {
    const CatItem *ci = cat_item(idx);
    const char *nome = ci ? ci->titulo : NULL;
    if (nome && nome[0]) {
      TxtLinha t2 = txt_linha_corta(TXT_COND_TITULO2, nome, 255, 255, 255, 255, NV_DETW_LOGO_MAXW * 0.5f);
      txt_desenhar_alpha(t2, NV_DETW2_X, baseY - t2.h, a);
    }
  }
}

// Minutes in a runtime text: "131 min", "1 h 54 min", "2h 5m", "42". 0 = none.
static int minutosDe(const char *txt) {
  int total = 0, n = 0, tem = 0;
  if (!txt) return 0;
  for (const char *p = txt; *p; p++) {
    if (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); tem = 1; continue; }
    if (tem && (*p == 'h' || *p == 'H')) { total += n * 60; n = 0; tem = 0; }
    else if (tem && *p != ' ') { total += n; n = 0; tem = 0; }
  }
  if (tem) total += n;
  return total;
}

static void heroWeb(float a, float desloc) {
  if (a <= 0.005f) return;
  const CatItem *ci = cat_item(idx);

  char ano[32], dur[64];
  partirMeta(fichaDe(idx), ano, sizeof ano, dur, sizeof dur);
  // FULL RELEASE DATE (Layout > Title page): the setting only reached the
  // episode cards, so the hero kept the bare year (Roro, 06/12). Compact and
  // day-first: "14 Jul 2025". TMDB's date arrives a moment after the page
  // opens; until then, and when it is missing, the year stays.
  if (ajustes_data_completa()) {
    // TMDB's date when the Details sheet has it, otherwise Cinemeta's.
    char rel[16] = "";
    const char *iso = extras_ficha_lancamento();
    if ((!iso || strlen(iso) < 10) && ci) { desc_lancamento(ci->imdb, rel, sizeof rel); iso = rel; }
    dataCompacta(iso, ano, sizeof ano);
  }

  // Em serie o web escreve "Roteirista:"/"Criador:"; em filme, "Diretor:".
  char sup[192] = "";
  if (ci && ci->direcao[0])
    snprintf(sup, sizeof sup, "%s: %s", i18n(ehSerie() ? "Roteirista" : "Diretor"),
             ci->direcao);

  const char *sin = sinopseDe(idx);

  // --- COLUMN ORDER, like the owner's reference -------------------------------
  //
  // From top to bottom: logo, meta line (year, seasons, rating), genres, who
  // directed, synopsis, resume line and finally the BUTTONS.
  //
  // Before, the buttons came right below the logo and genres/rating fell in the
  // footer, which split the title's information into two blocks with the action
  // in the middle. In the reference everything that DESCRIBES the title comes
  // together and the action closes the block — that is what the owner asked for
  // when comparing the two screens.
  //
  // It stays anchored at the BASE: the synopsis changes height with the text,
  // and anchoring at the top would make the button dance from title to title.
  // THE ACTION COMES RIGHT BELOW THE LOGO, and all the text that DESCRIBES the
  // title comes together, below it.
  //
  // It was the other way round: the actions closed the block, with ~500 px of
  // text above them — the only interactive target on the screen was the one
  // farthest from the top. MEASURED on the reference (TCL, 1920x1080): logo
  // 311..473, ACTIONS 509..608, support 640..685, synopsis 700..900, meta
  // 938..970, rating/country 1003..1045.
  //
  // This does NOT reintroduce the defect that motivated the old order. That one
  // was the information SPLIT IN TWO — part above the action, part in the
  // footer. Here the action goes up and the text goes down WHOLE, in a single
  // block. This file's own constants already described this order
  // (NV_DETW_GAP_ACOES is literally "acoes -> Diretor:"); it was the code that
  // had drifted from the token sheet.
  //
  // It still stacks FROM BOTTOM TO TOP and anchored at the base: the synopsis
  // changes height with the text, and anchoring at the top would make the whole
  // block dance from title to title. This was CONFIRMED on the device: between
  // the series (5 synopsis lines) and the movie (4) the two meta lines land at
  // exactly the same y (938 and 999) and so does the LAST synopsis line — what
  // grows upward is the rest of the stack.
  //
  // THE NEW GRID, measured on the TCL: actions 512..606, support 649..675,
  // synopsis in steps of 40 ending with the ink at 890, meta 1
  // (genres/date/IMDb) 938..968 and meta 2 (outline badge + country)
  // 999..1048.
  //
  // THE LOOSE GENRES LINE CEASED TO EXIST: on the device the genres open the
  // first meta line, and year and rating come after them, separated by a dot.
  // Here they were two lines — one with genres only, another with year and
  // duration — and the IMDb badge sat alone against the right edge of the
  // screen, half a meter from the block of text it belongs to.
  // Progress at 90% or more is a finished title, not a resume (the player
  // uses the same 90% line): "Resume available 100%" on a finished movie
  // (Roro, 1.5.76) becomes "Watched"; a finished episode shows nothing here.
  int vistoFilme = ci && !ehSerie() && ci->progresso >= 90;
  float temRetom = (ci && ((ci->progresso > 0 && ci->progresso < 90) || vistoFilme)) ? 1.0f : 0.0f;
  float hSin = 0.0f;
  if (sin) hSin = txt_bloco(TXT_COND_DET_SIN, sin, 255, 255, 255, -1.0f, 0.0f,
                            NV_DETW2_TEXTO_W, NV_DETW2_LD_SIN, 0.0f,
                            NV_DETW2_SIN_LINHAS);
  float yMeta2 = NV_DETW2_BASE - NV_DETW2_SELO_H;
  float yMeta1 = yMeta2 - NV_DETW2_META_GAP - NV_DETW2_M1_H;
  float ySin   = yMeta1 - NV_DETW2_GAP_SIN - hSin;
  float ySup   = sup[0] ? ySin - NV_DETW2_GAP_SUP : ySin;
  float yAcoes = ySup - NV_DETW2_GAP_ACOES - NV_DETW2_BTN_H;
  // STATE LINES BLOCK, stacked from bottom to top right above the buttons.
  // There are two, and the order has a reason: the resume explains the BUTTON
  // and stays glued to it; the schedule ("Próximo episódio T2E5 · em 3 dias")
  // explains the TITLE and sits above it.
  //
  // The schedule only takes height when there is a phrase. A series with no
  // record yet, or a record with no date and no known status, pushes nothing —
  // the line disappears, and the hero stays exactly as it was.
  char agLinha[200] = "";
  { const CatItem *ciAg = cat_item(idx);
    // Movies too: a followed movie's record says its next release (agenda.c).
    if (ciAg && ciAg->imdb[0])
      agenda_frase(ciAg->imdb, agLinha, sizeof agLinha); }
  float yEstado = yAcoes - NV_DETW_GAP_RETOM;
  float yRetom = yEstado, yAgenda = yEstado;
  if (temRetom > 0.0f) { yEstado -= NV_DETW_RETOM_H; yRetom = yEstado; }
  if (agLinha[0])      { yEstado -= NV_DETW_RETOM_H; yAgenda = yEstado; }

  // Rises a few pixels while coming in: it continues the art's movement instead
  // of appearing already in place. `desloc` is the document's scroll.
  float sobe = (1.0f - a) * 26.0f + desloc;
  yMeta2 += sobe; yMeta1 += sobe; ySin += sobe; ySup += sobe;
  yRetom += sobe; yAgenda += sobe; yAcoes += sobe; yEstado += sobe;

  // --- logo -----------------------------------------------------------------
  const char *arqLogo = logoDe(idx);
  // The logo is drawn 261 wide but the source art usually comes much bigger;
  // the 960 ceiling would already be enough, but when the same art also serves
  // the hero the item is promoted — that is why it goes through the same path.
  // tex_obter_larg with the width the logo OCCUPIES, and not tex_obter (generic
  // ceiling): with the single URL of artehero_url_logo_larg the open card
  // already decoded this same file at ~370 px, and the cache only hands over a
  // smaller texture while it reprocesses if it has at least half of what was
  // asked. Asking for the ceiling, the logo vanished for a moment when opening
  // the title; asking for the real width, it appears at once and swaps to the
  // sharp one right after.
  GLuint texLogo = arqLogo ? tex_obter_larg_qualquer(arqLogo, NV_DETW_LOGO_MAXW) : 0;
  // THE WRITTEN NAME IS ONLY A FALLBACK. While the logo is still on its way the
  // box stays empty, and the logo comes in on a short fade — instead of the
  // name appearing and being swapped for the logo an instant later, on every
  // opening ("nao ta suave como o fundo do hero", owner, 21/09/2026). The name
  // only comes out when there is NO logo to wait for: the title has none, or the
  // cache already tried and failed.
  static char  logoVisto[600];
  static Uint32 logoDesde;
  float aLogo = a;
  if (texLogo) {
    if (!arqLogo || strcmp(logoVisto, arqLogo)) {
      snprintf(logoVisto, sizeof logoVisto, "%s", arqLogo ? arqLogo : "");
      logoDesde = SDL_GetTicks();
    }
    { float f = (float)(SDL_GetTicks() - logoDesde) / 260.0f;
      if (f < 1.0f) aLogo *= f < 0.0f ? 0.0f : f; }
  } else logoVisto[0] = 0;
  int mostraNome = !texLogo && (!arqLogo || tex_falhou(arqLogo));
  if (texLogo) {
    float asp = tex_aspecto(arqLogo);
    if (asp <= 0.0f) asp = 2.5f;
    float h = NV_DETW_LOGO_H, w = h * asp;
    if (w > NV_DETW_LOGO_MAXW) { w = NV_DETW_LOGO_MAXW; h = w / asp; }
    // The logo settles above the TOP OF THE STATE BLOCK, whatever it is.
    //
    // DEFECT FIXED on 16/09, seen by the owner on an ended series: this line
    // looked only at `temRetom`. With a logo on screen, no progress and WITH a
    // schedule line ("Show ended · last episode on 13 November 2025"), the logo
    // anchored at `yAcoes` while the schedule was drawn one line above that —
    // that is, INSIDE the logo's box. The two things came out one on top of the
    // other.
    //
    // `yEstado` is already the top of the block after stacking resume and
    // schedule (zero, one or both), which is exactly the anchor that the branch
    // WITHOUT a logo, ten lines below, always used. The two branches now agree,
    // which is what stops the defect from coming back on the next new state.
    float baseLogo = (temRetom > 0.0f || agLinha[0] ? yEstado : yAcoes)
                     - NV_DETW_LOGO_GAP;
    GfxRect r = { NV_DETW2_X, baseLogo - h, w, h };
    gfx_tex_aspect_atual = 0.0f;   // the logo already comes in the right proportion
    // BLACK LOGO BECOMES WHITE. TMDB serves the same mark in a light and a dark
    // version and does NOT say which is which — there is no field for it, and
    // the web app's own ranking orders only by language and rating. When the
    // dark one falls, it shows up black on a dark backdrop and the title
    // vanishes from the screen: that is what happened with "The Invite".
    //
    // The decision is by MEASUREMENT, not by a fixed rule: tex_luminancia
    // returns the mean of the opaque pixels, computed once on the decode thread.
    // Only truly dark art is tinted; a light or COLORED logo (the gold, the red)
    // passes through intact via GFX_TEXTO, because flattening it to white would
    // be trading one defect for another.
    //
    // -1 = still loading: treat as light and do not tint. Erring on the side of
    // not touching the art is right while it is not known.
    { GfxModo m = tex_marca_escura(arqLogo) ? GFX_MARCA : GFX_TEXTO;
      gfx_rect(r, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aLogo); }
  } else if (mostraNome) {
    // With no logo, the NAME. The box height stays the logo's, so that the
    // button row does not jump between a title with a logo and one without.
    const char *nome = tituloDe(idx);
    if (nome) {
      TxtLinha t2 = txt_linha_corta(TXT_COND_TITULO1, nome, 255, 255, 255, 255,
                                    NV_DETW_LOGO_MAXW);
      // Same anchor as the logo: above the resume when there is one, otherwise the
      // actions. The BOX height stays the logo's, so that the action row does
      // not jump between a title with a logo and one without.
      float baseLogo = (temRetom > 0.0f || agLinha[0] ? yEstado : yAcoes)
                       - NV_DETW_LOGO_GAP;
      txt_desenhar_alpha(t2, NV_DETW2_X,
                         baseLogo - NV_DETW_LOGO_H
                                  + (NV_DETW_LOGO_H - t2.h) * 0.5f, a);
    }
  }

  // --- buttons --------------------------------------------------------------
  // In FLOW, with 24px between neighbors — not the 63 that came from the web.
  // MEASURED on the device: pill 96..417, circles centered at 488.5 and 608.5
  // (step 120, diameter 96), which gives 23.5 and 24 of gap. The circles are 96
  // and not 84, and sit 1px taller than the pill (511..606 against 512..606),
  // which in practice is the same vertical center — and that is how they line up
  // here.
  //
  // Two label states, measured: "Retomar T2E3" when there is progress,
  // "Reproduzir" when there is not. (The web has a third, "Proximo T2E4", which
  // comes from the next unwatched episode — the native catalog does not keep
  // which episodes have been seen, so that state has nowhere to come from.)
  // THREE states, like the web: "Retomar TxEy" (in progress), "Próximo TxEy"
  // (first unwatched) and "Reproduzir" (never opened). The third state was
  // taken as impossible here; it is possible since extras_ep_visto exists.
  char rot[48];
  { int t = 0, e = 0, de = 0;
    if (ehSerie() && episodioAlvo(&t, &e, &de) && t > 0 && e > 0 && de >= 2)
      // i18n IN THE FORMAT AND IN THE WORD. The assembled phrase never matches a
      // key (see idioma.h), so translating only in the drawing left "Retomar
      // T1E1" in Portuguese with the interface in English — issue #12. The T/E
      // also changes: in English the abbreviation is S/E.
      snprintf(rot, sizeof rot, i18n("%s T%dE%d"),
               i18n(de == 2 ? "Retomar" : "Próximo"), t, e);
    else if (ci && ci->progresso > 0 && ci->progresso < 90) snprintf(rot, sizeof rot, "Retomar");
    else snprintf(rot, sizeof rot, "Reproduzir");
    // 1.6: THE BUTTON SAYS EXACTLY WHAT PLAYS. A series that was never opened
    // names its first episode ("Play S1E1"), and a resume says how much is left
    // ("Resume S1E2 · 18m left"), from the episode's or the movie's runtime.
    if (ajustes_estilo16()) {
      if (ehSerie() && de < 2 && t > 0 && e > 0 && !strcmp(rot, "Reproduzir"))
        snprintf(rot, sizeof rot, i18n("%s T%dE%d"), i18n("Reproduzir"), t, e);
      int pr = 0, minTot = 0;
      if (ci && ci->progresso > 0 && ci->progresso < 90) {
        if (!ehSerie()) { pr = ci->progresso; minTot = minutosDe(dur); }
        else if (de == 2 && ci->temporada == t && ci->episodio == e) {
          pr = ci->progresso;
          for (int k = 0, nk = cat_n_episodios(idx); k < nk; k++) {
            const CatEp *ek = cat_episodio(idx, k);
            if (ek && ek->temporada == t && ek->episodio == e) { minTot = minutosDe(ek->duracao); break; }
          }
        }
      }
      if (pr > 0 && minTot > 0) {
        int falta = (minTot * (100 - pr) + 50) / 100;
        char base[48]; snprintf(base, sizeof base, "%s", i18n(rot));
        if (falta < 1) falta = 1;
        if (falta >= 60)
          snprintf(rot, sizeof rot, i18n("%s · faltam %d h %d min"), base, falta / 60, falta % 60);
        else
          snprintf(rot, sizeof rot, i18n("%s · faltam %d min"), base, falta);
      }
    } }

  { float cyBtn = yAcoes + NV_DETW2_BTN_H * 0.5f;
    int nb = 0, n = nBotoes();
    // Switching title with the focus on the last circular of a MOVIE and landing
    // on a series would leave `botao` = 3 on a row of 3 buttons: none would
    // appear focused and OK would not find an action. Fixed here, in the
    // drawing, which every frame goes through.
    if (botao >= n) botao = n - 1;
    float bx = NV_DETW2_X;
    GfxRect rp = { bx, yAcoes, larguraPrimario(rot), NV_DETW2_BTN_H };
    desenhaBotaoF(rp, rot, 0, focoBtnA[nb], a);
    if (a > 0.3f) ponteiro_alvo(rp.x, rp.y, rp.w, rp.h, ponteiroDetalhe, NULL, -1, nb);
    bx += rp.w + NV_DETW2_BTN_GAP; nb++;
    if (temInicio()) {
      // "Assistir do comeco" between the primary and the circulars (issue #46).
      const char *rotIni = i18n("Assistir do começo");
      GfxRect rs = { bx, yAcoes, larguraSecundario(rotIni), NV_DETW2_BTN_H };
      botao_pilula(rs, rotIni, NULL, focoBtnA[nb], 0, 0, a);
      if (a > 0.3f) ponteiro_alvo(rs.x, rs.y, rs.w, rs.h, ponteiroDetalhe, NULL, -1, nb);
      bx += rs.w + NV_DETW2_BTN_GAP; nb++;
    }
    if (temLembrar()) {
      const CatItem *ciL = cat_item(idx);
      GfxRect rs = { bx, cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      desenhaLembreteF(rs, ciL && agenda_lembrete(ciL->imdb),
                       focoBtnA[nb], a);
      if (a > 0.3f) ponteiro_alvo(rs.x, rs.y, rs.w, rs.h, ponteiroDetalhe, NULL, -1, nb);
      bx += NV_DETW2_CIRC + NV_DETW2_BTN_GAP; nb++;
    }
    for (; nb < n; nb++) {
      GfxRect rc = { bx, cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      desenhaBotaoF(rc, NULL, acaoEm(nb), nb < DET_NBTN_ANIM ? focoBtnA[nb] : 0.0f, a);
      if (a > 0.3f) ponteiro_alvo(rc.x, rc.y, rc.w, rc.h, ponteiroDetalhe, NULL, -1, nb);
      bx += NV_DETW2_CIRC + NV_DETW2_BTN_GAP;
    } }

  // How much of the 1.6 circular caption is showing (see rotuloCircular).
  float aLeg = 0.0f;
  if (ajustes_estilo16() && nivel == 0) {
    int n = nBotoes();
    for (int nb = 1; nb < n && nb < DET_NBTN_ANIM; nb++)
      if (rotuloCircular(acaoEm(nb)) && focoBtnA[nb] > aLeg) aLeg = focoBtnA[nb];
  }

  // --- AGENDA line ----------------------------------------------------------
  // Highlight color and not white: it is the only line in the hero that talks
  // about a FUTURE date, and at 3 m it needs to set itself apart from the resume
  // right below without becoming a second title. The text already comes
  // translated and written out in full from agenda.c — there is no second date
  // formatter in this file.
  if (agLinha[0]) {
    float ar, ag, ab;
    // WITH THE ALARM CLOCK IN FOCUS, this line stops talking about the TITLE and
    // talks about the BUTTON — name, state and what it really does. It is the
    // caption that a mute circular has nowhere to put, and it lands exactly at
    // the point where the eye has already gone: 37px above the button that just
    // received focus.
    //
    // The mechanism's phrase comes along on purpose. On a TV there is no
    // notification — neither webOS nor Tizen delivers anything to a closed app —
    // and "Lembrar-me" alone promises a warning that does not exist. The Agenda
    // screen already says this once; here is where the doubt arises.
    char leg[220];
    int emFoco = nivel == 0 && temLembrar() && acaoEm(botao) == ACAO_LEMBRAR;
    int ligado = 0;
    { const CatItem *ciL = cat_item(idx);
      ligado = ciL && ciL->imdb[0] && agenda_lembrete(ciL->imdb); }
    if (emFoco) {
      snprintf(leg, sizeof leg, "%s \xc2\xb7 %s", rotuloLembrar(),
               i18n("o aviso aparece quando você abrir o app no dia"));
    } else {
      snprintf(leg, sizeof leg, "%s", agLinha);
    }
    // ALWAYS WHITE (owner, 21/09/2026: "mantenha o texto sempre em branco").
    // It was the highlight color — pink on an orange gravel does not read.
    ar = ag = ab = 1.0f;
    (void)ligado;
    { TxtLinha l = txt_linha_corta(TXT_COND_CAPTION, leg, (int)(ar * 255.0f + 0.5f),
                                   (int)(ag * 255.0f + 0.5f),
                                   (int)(ab * 255.0f + 0.5f), 255,
                                   NV_DETW2_TEXTO_W);
      txt_desenhar_alpha(l, NV_DETW2_X, yAgenda + (NV_DETW_RETOM_H - l.h) * 0.5f,
                         temRetom > 0.0f ? a : a * (1.0f - aLeg)); }
  }

  // --- 1.6 caption of the focused circular ---------------------------------
  if (aLeg > 0.0f) {
    int n = nBotoes();
    for (int nb = 1; nb < n && nb < DET_NBTN_ANIM; nb++) {
      const char *lg = rotuloCircular(acaoEm(nb));
      if (!lg || focoBtnA[nb] <= 0.01f) continue;
      float y = temRetom > 0.0f ? yRetom : yAcoes - NV_DETW_GAP_RETOM - NV_DETW_RETOM_H;
      TxtLinha l = txt_linha(TXT_COND_CAPTION, i18n(lg), 255, 255, 255, 255);
      txt_desenhar_alpha(l, NV_DETW2_X, y + (NV_DETW_RETOM_H - l.h) * 0.5f,
                         a * 0.92f * focoBtnA[nb]);
    }
  }

  // --- linha de retomada ----------------------------------------------------
  if (temRetom > 0.0f && aLeg < 0.999f) {
    char ln[160];
    if (vistoFilme)
      snprintf(ln, sizeof ln, "%s", i18n("Assistido"));
    else if (ci->temporada > 0)
      snprintf(ln, sizeof ln, i18n("Retomada disponível   %d%%   Episódio T%dE%d"),
               ci->progresso, ci->temporada, ci->episodio);
    else
      snprintf(ln, sizeof ln, i18n("Retomada disponível   %d%%"), ci->progresso);
    TxtLinha l = txt_linha(TXT_COND_CAPTION, ln, 255, 255, 255, 255);
    txt_desenhar_alpha(l, NV_DETW2_X, yRetom + (NV_DETW_RETOM_H - l.h) * 0.5f,
                       a * 0.82f * (1.0f - aLeg));
  }

  // --- "Roteirista: ..." / "Diretor: ..." ------------------------------------
  // Same SIZE as the synopsis, and not a smaller one: in the reference the "R"
  // of "Roteirista" and the "C" of the synopsis measure the same 20 of cap
  // height. It was at TXT_DET_META (25) against TXT_DET_SIN (26) from a web
  // measurement, where the two lines do diverge.
  if (sup[0]) {
    TxtLinha l = txt_linha_corta(TXT_COND_DET_SIN, sup, 179, 179, 179, 255,
                                 NV_DETW2_TEXTO_W);
    txt_desenhar_alpha(l, NV_DETW2_X, ySup, a);
  }

  // --- sinopse --------------------------------------------------------------
  if (sin) txt_bloco(TXT_COND_DET_SIN, sin, 255, 255, 255, NV_DETW2_X, ySin,
                     NV_DETW2_TEXTO_W, NV_DETW2_LD_SIN, a, NV_DETW2_SIN_LINHAS);

  // --- meta line 1: genres • genres  ·  year  ·  [IMDb] rating ---------------
  //
  // A single line, in the device's order. The IMDb badge goes in HERE, at the
  // end of the groups, and not against the right edge of the screen: it was
  // orphaned, more than 1000px from the text it is part of, because the
  // inherited value was NV_DETW_DIR.
  //
  // Two different separator dots, and the color difference is what groups the
  // line — see desenhaPonto.
  {
    float x = NV_DETW2_X, yc = yMeta1 + NV_DETW2_M1_H * 0.5f;
    const CatItem *badgeItem=cat_item(idx);
    if(badgeItem)x+=badges_desenhar(badges_provedor(badgeItem->provNome),x,yc-14,150,28,a);
    int algo = 0;
    // GENRES without the first field. `genero` comes from the catalog as
    // "Programa de TV · Ação · Aventura" and the first piece is always the TYPE
    // (see catalogo.c:539) — the reference does not show it on the meta line,
    // only the genres. Each one becomes its own piece with the "•" between them.
    const char *g = generoDe(idx);
    if (g) {
      const char *p = strstr(g, "\xc2\xb7");
      while (p) {
        char termo[80]; size_t n;
        p += 2; while (*p == ' ') p++;
        const char *fim = strstr(p, "\xc2\xb7");
        n = fim ? (size_t)(fim - p) : strlen(p);
        while (n && p[n-1] == ' ') n--;
        if (n && n < sizeof termo) {
          memcpy(termo, p, n); termo[n] = 0;
          if (algo) {
            desenhaPonto(x + NV_DETW2_BULLET_SEP, yc, 0.702f, a);   // 179
            x += NV_DETW2_BULLET_SEP * 2 + NV_DETW2_PONTO_D;
          }
          TxtLinha lt = txt_linha(TXT_COND_DET_SIN, termo, 179, 179, 179, 255);
          txt_desenhar_alpha(lt, x, yc - lt.h * 0.5f, a);
          x += lt.w; algo = 1;
        }
        p = fim;
      }
    }
    // YEAR. On a series the reference writes "2023-" and on a movie the full
    // date; the catalog only keeps the year in both cases (descoberta.c cuts the
    // series' dash on purpose), so the year comes out. Empty when the metadata
    // has not arrived yet — and then the whole group disappears, with no
    // fallback value.
    if (ano[0]) {
      if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);    // 128
                  x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
      TxtLinha la = txt_linha(TXT_COND_DET_SIN, ano, 179, 179, 179, 255);
      txt_desenhar_alpha(la, x, yc - la.h * 0.5f, a);
      x += la.w; algo = 1;
    }
    // The catalog's IMDb rating; when the catalog has none, IMDb's own (same
    // source as the episode ratings below, imdbep.h).
    { int nt = (ci && badge_imdb_visivel()) ? imdbep_nota_item(ci) : 0;
      if (nt > 0) {
        if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
                    x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
        x += desenhaSeloImdb(x, yc, nt, a);
        algo = 1;
      }
    }
    // The episode the Play button points at (resume / next / focused) gets its
    // own IMDb rating right after the show's: "[IMDb] 9.0  [S6 E6] 8.7".
    if (ci && ehSerie() && badge_imdb_visivel()) {
      int t = 0, e = 0;
      if (episodioAlvo(&t, &e, NULL) && t > 0 && e > 0) {
        int ne = imdbep_nota(ci->imdb, t, e);
        if (ne > 0) {
          char et[24];
          badge_imdb_ep_etiqueta(et, sizeof et, t, e);
          // The text column (1040), not the 640 of the synopsis: a long genre
          // list used to push the badge out and it silently disappeared.
          if (x + 14.0f + badge_imdb_ep_largura(et, ne) <= NV_DETW2_X + NV_DETW2_TEXTO_W) {
            x += algo ? 14.0f : 0.0f;
            x += badge_imdb_ep(x, yc - BADGE_H * 0.5f, et, ne, 0, a);
            algo = 1;
          }
        }
      }
    }
    const int fontes[] = { EX_TOMATOES, EX_TRAKT };
    for(int i=0;i<2;i++) {
      int n=extras_nota(fontes[i]);
      if(n<=0) continue;
      // Rotten Tomatoes: FRESH tomato from 60% up, the green SPLAT below — it is
      // the site's own convention, and the icon is what gives the verdict before
      // the number. Trakt: the WORDMARK (name), not the icon.
      const char *marca;
      if(fontes[i]==EX_TOMATOES) marca=extras_caminho_marca_nome(n>=600?"tomatoes_fresh":"tomatoes_rotten");
      else marca=extras_caminho_marca_nome("trakt_wordmark");
      GLuint logo=tex_obter(marca);
      char valor[20];snprintf(valor,sizeof valor,"%d%%",n/10);
      TxtLinha lv=txt_linha(TXT_COND_DET_META2,valor,220,220,225,255);
      float mh=fontes[i]==EX_TRAKT?22.0f:32.0f,mw=mh;
      if(logo){float ap=tex_aspecto(marca);if(ap>0)mw=mh*ap;if(mw>110)mw=110;}
      if(x+24+mw+10+lv.w>NV_DETW2_X+NV_HERO_SIN_W)break;
      x+=24;
      // GFX_TEXTO and not GFX_SNAP: SNAP ignores the texture's alpha and the tomato
      // came out with a dark square around it. TEXTO preserves the RGB and uses
      // the alpha. Trakt's wordmark is dark: it goes through GFX_MARCA, which
      // tints the alpha.
      if(logo){GfxModo m=fontes[i]==EX_TRAKT&&tex_marca_escura(marca)?GFX_MARCA:GFX_TEXTO;
        gfx_rect((GfxRect){x,yc-mh*.5f,mw,mh},logo,m,0,0,0,0,.93f,.94f,.96f,a);}
      else {TxtLinha label=txt_linha(TXT_COND_MINI,extras_fonte_marca(fontes[i]),200,200,205,255);
        txt_desenhar_alpha(label,x,yc-label.h*.5f,a);mw=label.w;}
      x+=mw+10;txt_desenhar_alpha(lv,x,yc-lv.h*.5f,a);x+=lv.w;
    }
    // HOW MUCH OF THE SERIES YOU HAVE ALREADY SEEN, at the end of the meta line.
    //
    // It sits HERE and not in the state block right above the buttons because
    // that one talks about the NEXT STEP ("Retomada disponivel 42%", "Proximo
    // episodio T3E9") and this one talks about the WORK, like the year and the
    // ratings beside it. They are two subjects and the hero already stacks too
    // many lines.
    //
    // ZERO EXTRA REQUESTS: the two counters come from the top of the same
    // /shows/<id>/progress/watched response that the "seen" mark on the episode
    // card already downloads. See extras_progresso_serie.
    //
    // IT DOES NOT SHOW when the history has not yet arrived nor when the series
    // has not premiered — 0% there would be a statement about nothing, and
    // Trakt's denominator ("aired") already discounts what is yet to air. It
    // also does not show on a movie, where the question is different and the
    // resume bar already answers it.
    if (ehSerie()) {
      int vis = 0, exib = 0;
      if (extras_progresso_serie(&vis, &exib)) {
        char pct[48];
        int p100 = (vis * 200 + exib) / (exib * 2);   // arredonda, sem float
        snprintf(pct, sizeof pct, i18n("%d%% assistido · %d de %d"),
                 p100, vis, exib);
        { TxtLinha lp = txt_linha(TXT_COND_DET_SIN, pct, 179, 179, 179, 255);
          if (x + NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D + lp.w
              <= NV_DETW2_X + NV_HERO_SIN_W) {
            desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
            x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D;
            txt_desenhar_alpha(lp, x, yc - lp.h * 0.5f, a);
            x += lp.w;
          } }
      }
    }
  }

  // --- meta line 2: [rating | status]  ·  duration  ·  country -------------
  //
  // The age rating and the production status live INSIDE the same outline
  // badge, with a divider between them ("TV-MA | RENOVADA", "R | LANÇADO").
  // Here the rating was a loose badge on the line above.
  //
  // STATUS: the CatItem does not have the field. It stays NULL, and the badge
  // comes out with only the rating — no divider and no fallback text. Stamping
  // "LANÇADO" on everything would repeat the mistake that already took out the
  // fixed "14" rating and the demo cast from here.
  //
  // DURATION only on a MOVIE. On a series the second field of `meta` is the
  // season count ("3 temporadas"), and the reference does not show it in the
  // hero — the ones that count seasons are the tabs right below the fold, which
  // this screen already draws. Repeating the information here would add what
  // the device took out.
  {
    float x = NV_DETW2_X, yc = yMeta2 + NV_DETW2_SELO_H * 0.5f;
    int algo = 0;
    const char *status=NULL,*raw=extras_ficha_status();
    if(ehSerie()) {
      if(!strcmp(raw,"canceled")||!strcmp(raw,"Canceled"))status="CANCELADA";
      else if(!strcmp(raw,"ended")||!strcmp(raw,"Ended"))status="FINALIZADA";
      else if(!strcmp(raw,"returning series"))status="EM EXIBIÇÃO";
      else if(!strcmp(raw,"renewed"))status="RENOVADA";
    }
    if ((ci && ci->classificacao[0]) || status) {
      x += desenhaSeloMeta(x, yMeta2, ci && ci->classificacao[0] ? ci->classificacao : status,
                           ci && ci->classificacao[0] ? status : NULL, a);
      algo = 1;
    }
    if (!ehSerie() && dur[0]) {
      if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
                  x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
      TxtLinha ld = txt_linha(TXT_COND_DET_META2, dur, 255, 255, 255, 255);
      txt_desenhar_alpha(ld, x, yc - ld.h * 0.5f, a);
      x += ld.w; algo = 1;
    }
    if (ci && ci->pais[0]) {
      if (algo) { desenhaPonto(x + NV_DETW2_SEP, yc, 0.502f, a);
                  x += NV_DETW2_SEP * 2 + NV_DETW2_PONTO_D; }
      TxtLinha lp = txt_linha(TXT_COND_DET_META2, ci->pais, 255, 255, 255, 255);
      txt_desenhar_alpha(lp, x, yc - lp.h * 0.5f, a);
    }
  }
}

// ---------------------------------------------------------------------------
// PAGINA: temporadas, episodios, abas de informacao, elenco
// ---------------------------------------------------------------------------

// REAL number of the season at position `c`. A series that starts at 2 (which
// happens when Cinemeta does not have 1) showed "Temporada 1" pointing to 2,
// and the list below did not match the label.
static int temporadaEm(int c) {
  const CatItem *ci = cat_item(idx);
  if (ci && ci->nTemporadas > 0)
    return (c >= 0 && c < ci->nTemporadas) ? ci->temporadas[c] : ci->temporadas[0];
  return c + 1;
}
static void rotuloTemporada(int c, char *dst, size_t n) {
  int s = temporadaEm(c);
  if (s == 0) snprintf(dst, n, "Especiais");
  else snprintf(dst, n, i18n("Temporada %d"), s);
}
static float larguraTemporada(int c) {
  char rot[32]; rotuloTemporada(c, rot, sizeof rot);
  TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, rot, 255, 255, 255, 255);
  return l.w + NV_DETP_TEMP_PADX * 2;
}
static float larguraAbaInfo(int i) {
  TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], 255, 255, 255, 255);
  return l.w;
}

// HAS THIS EPISODE NOT AIRED YET?
//
// Cinemeta's `videos` lists the WHOLE season, including what is yet to premiere
// — and until now the list drew those episodes exactly like one you just had
// not seen. The card invited you to open what does not exist: OK led to a
// source search that never finds anything, and the only sign on screen was the
// ABSENCE of the Trakt rating badge, which is the same state as an obscure
// series nobody rated. Two different states drawn the same, which is the defect
// this file has already fixed three times elsewhere.
//
// THE SOURCE IS TMDB's `next_episode_to_air`, and it costs no request at all:
// it comes in the same /tv/<id> body that the page already downloads for
// networks, seasons and "mais como este" (see the schedule note in extras.h).
// What it says is the POSITION of the next episode to premiere; from there on,
// in order (season, episode), nothing has aired.
//
// WHY NOT BY THE EPISODE'S OWN DATE, which would be the obvious path:
// CatEp.data already arrives FORMATTED in full ("24 de setembro de 2026")
// because that is how the reference shows it, and the ISO is discarded at
// parse. Going back from it to a date would require recognizing month names —
// in Portuguese AND in English, because the formatting goes through i18n.
// Comparing episode position is exact and does not depend on language.
//
// WITHOUT A SCHEDULE NOTHING IS ASSERTED. An ended series, TMDB without the
// field or a response that has not arrived yet return 0, and then every
// episode goes back to being an ordinary episode. Saying "nao exibido" without
// a source would be inventing metadata, which is what PRODUCT.md forbids and
// what already took the fixed "14" rating out of here.
static int epNaoExibido(const CatEp *ep) {
  int t = extras_agenda_temporada(), e = extras_agenda_episodio();
  if (!ep || t <= 0 || e <= 0) return 0;
  if (ep->temporada != t) return ep->temporada > t;
  return ep->episodio >= e;
}

// WHAT THE SEASONS ROW DID NOT SAY.
//
// The pills were "Temporada 1 | Temporada 2 | Temporada 3" and nothing more.
// Whoever arrives at a five-season series has no way to know, without going
// down and counting cards, how many episodes each one has, how much of each
// they have seen, or that the current one is still on the air. The three
// answers are already IN MEMORY — the episode catalog, the vistoep map and the
// TMDB schedule —, and none of them costs a request.
//
// WHY A LINE AND NOT A SECOND FLOOR INSIDE THE PILL: the pill is 269x83
// MEASURED on the reference, with one 32 line; cramming a second text in there
// would force growing the piece (and the whole row with it) to say about five
// seasons what only matters for the chosen one. And the summary would change
// width with each season, making the neighboring pills dance when the focus
// moved.
//
// WHY ABOVE THE PILLS AND NOT BETWEEN THEM AND THE CARDS: between the two rows
// 43 px are left (1243 -> 1286) and the card's focus ring eats 4 of them; a
// 23 px line there sits 5 px from the ring, squeezed between two big blocks.
// Above, ~130 px are left — and it is the slot of the "Temporadas" header that
// was removed for repeating the pills' label. This text repeats nothing.
//
// AND IT FOLLOWS THE FOCUS, not OK: `temporada` is rewritten from the focused
// column every frame (detail_atualizar), so sweeping the row with the D-pad
// keeps counting each season as it passes. It was exactly the information that
// was missing at the moment of choosing.
static void contarTemporada(int *total, int *vistos, int *futuros, int *sabe) {
  const CatItem *ci = cat_item(idx);
  int alvo = temporadaEm(temporada), n = cat_n_episodios(idx), i;
  *total = *vistos = *futuros = 0;
  // TRI-STATE, and that is the whole point: vistoep separates "not seen" from
  // "we do not know" (see vistoep.h). Without a map for this series the line
  // does NOT write "0 assistidos" — it omits the clause, because zero would be
  // a statement about what nobody told us. The same reason the card does not
  // draw a "not watched" badge while Trakt has not responded.
  *sabe = ci && ci->imdb[0] && vistoep_conhecido(cat_id_fonte(ci));
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episodio(idx, i);
    if (!e || e->temporada != alvo) continue;
    (*total)++;
    // Not aired WINS over seen: an episode that is yet to air cannot enter the
    // count of what you watched, even if the map says it did (Trakt accepts
    // marking anything). Without this order the same episode would be counted
    // twice and the sum of the clauses would exceed the total.
    if (epNaoExibido(e)) { (*futuros)++; continue; }
    if (*sabe && vistoep_estado(cat_id_fonte(ci), e->temporada, e->episodio) == 1)
      (*vistos)++;
  }
}

static void resumoTemporada(float x, float yPilulas, float a) {
  char linha[192];
  int total = 0, vistos = 0, futuros = 0, sabe = 0;
  size_t k = 0;
  contarTemporada(&total, &vistos, &futuros, &sabe);
  if (total <= 0) return;
  // The format goes through i18n BEFORE the snprintf, as the hero's progress
  // line already does: the assembled string would never match a key in the
  // table.
  //
  // WITH HISTORY THE LINE IS A FRACTION, and not two loose numbers. "24
  // episódios · 11 assistidos" forces the eye to subtract to know where the
  // person is; "11 de 24 assistidos" already IS the answer, and it is the SAME
  // form the hero's progress line uses for the whole series ("%d de %d") — the
  // same idea written the same way in both places on the screen.
  //
  // Without history no fraction is possible and the total is left, which is
  // still new information: how many episodes this season has.
  if (sabe)
    k += (size_t)snprintf(linha + k, sizeof linha - k,
                          i18n("%d de %d assistidos"), vistos, total);
  else
    k += (size_t)snprintf(linha + k, sizeof linha - k,
                          i18n(total == 1 ? "%d episódio" : "%d episódios"),
                          total);
  if (futuros > 0)
    snprintf(linha + k, sizeof linha - k,
             i18n(futuros == 1 ? " · %d ainda não exibido"
                               : " · %d ainda não exibidos"), futuros);
  // #BEC0C8: the step of "label, caption, reference value" on the text ladder
  // (DESIGN.md section 2). It is not the footer floor (#9699A2) because this is
  // the information the row started giving, and not a provenance note; and it
  // is not white because white here would compete with the work's title right
  // above and with the pills' own label right below.
  { TxtLinha l = txt_linha(TXT_COND_DET_META2, linha, 190, 192, 200, 255);
    txt_desenhar_alpha(l, x, yPilulas - NV_DETP_TEMP_RESUMO_DY - l.h, a); }
}

// Season tab: 80 tall, radius 40 (pill), 1px border of
// rgba(255,255,255,0.16). Three MEASURED states, and not two:
//   normal      #222     text rgb(179,179,179)
//   chosen      #2d2d2d  white text
//   focused     #f5f5f5  text #111, no border
// Without the middle state, the user loses track of which season they are in as
// soon as the focus goes down to the list.
static void desenhaTemporada(GfxRect r, int c, float f, float a) {
  char rot[32]; rotuloTemporada(c, rot, sizeof rot);
  int sel = (c == temporada);
  float raio = NV_RAIO_PILL;
  // EVERY season is a CHIP, chosen or not. Before, only the chosen one had a
  // container and the others were loose text over the background — they did not
  // read as a group of buttons, and there was no way to guess they were
  // clickable.
  //
  // MEASURED on the reference: #2D2D2D chips of 285x83; the CHOSEN one is
  // distinguished by the white TEXT (the background stays #2D2D2D), and the
  // FOCUSED one INVERTS — almost white background, dark text, NO ring.
  //
  // What was here put a white ring around it and left the middle at #2D2D2D with
  // gray 170 text: the focused item became the DIMMEST of the row, read on the
  // TV as "disabled". The inversion is the same focus language as the hero's
  // circular buttons, measured on the same reference — focus and "chosen" stop
  // colliding without needing two grays that at 3 meters nobody tells apart.
  // FIXED on 16/09/2026, the owner looking at the capture: "aqui tem que ser
  // fill quando selecionado e nao o contorno". The chosen-without-focus had a
  // #C2C4C9 ring over a #363636 middle almost equal to the others' — the ring
  // did all the work, and a ring is what the rule forbids.
  //
  // Now they are THREE FILLS of the same family, like the Library's tab bar and
  // the Serie|Episodio selector: #222 on the one that is nothing, 60% of the
  // focus surface (#939393) on the chosen one at rest, #F5F5F5 on the focused.
  // Three well-separated steps at 3 meters, and none of them is an outline.
  // The three steps in the HIGHLIGHT COLOR (layout.h): full on the focused,
  // 60% on the chosen at rest, #222 on the one that is nothing.
  float fr, fg, fb, ti = ajustes_acento_tinta(&fr, &fg, &fb);
  { float br = sel ? fr * 0.6f : 0.133f, bg = sel ? fg * 0.6f : 0.133f,
          bb = sel ? fb * 0.6f : 0.133f;
    gfx_cor(r, raio, br + (fr - br) * f, bg + (fg - bg) * f, bb + (fb - bb) * f, a); }
  // Text: light gray on the one that is nothing; over the highlight, the ink
  // that contrasts with it (ti), stepped in the middle of the spring.
  { int t = (int)(ti * 255.0f + 0.5f);
    int cor = (sel || f > 0.5f) ? t : 179;
    TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, rot, cor, cor, cor, 255);
    // 500 weight on Inter Regular: a second pass half a pixel to the right.
    txt_peso(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a, 0.5f); }
}

// The `.series-episode-overlay` gradient: vertical linear from rgba(0,0,0,0.06)
// to 0.95, with stops at 22% (0.18), 52% (0.62) and 82% (0.86). The shader has
// no mode for it — gfx.c is another agent's file — and the GFX_VEU that exists
// darkens the left TOO, which here would wipe out half the card.
//
// It comes out in strips anchored at the BASE: each strip is a rounded
// rectangle that goes from a height to the end of the thumbnail, with the same
// absolute radius. That way the bottom corners follow the thumbnail (a strip
// with square corners would put two dark teeth outside the rounding) and the
// stacking reproduces the ramp, because compositing N layers of alpha `d`
// gives 1-(1-d)^n.
// THE CARD'S VEIL, IN ONE PASS AND WITHOUT STRIPS.
//
// There were 14 stacked rectangles, one per ramp step, each a full-width quad
// with SDF. On a 55" TV the steps SHOW: the owner sent a photo of the card with
// the strips countable by eye. Raising the number of steps does not fix it —
// the eye sees the second derivative and the seam between strips keeps showing,
// which is the same reason GFX_VEU_BAIXO squares the smoothstep.
//
// The ramp did not change (the five stops of the web's `linear-gradient`); it
// just started being evaluated in the fragment. See GFX_VEU_CARD in gfx.h. As a
// bonus that is 14 fewer fill passes per card, on a Mali-G71 that is already
// this screen's bottleneck.
//
// THE RADIUS COMES FROM THE HEIGHT, and not from min(w,h). The shader
// normalizes by `p = (uv - 0.5) * vec2(w/h, 1.0)`: the VERTICAL half-extent is
// always 0.5, so `raio * h` is the radius in pixels and the width does not
// enter the calculation (see gfx.h). Here the two came out the same by luck —
// the thumbnail is 640x414, and the smaller side IS the height —, but the wrong
// idiom has already produced four photographed defects in this repository, and
// a card narrower than tall (if the row ever changes shape) would come out with
// a capsule tip.
static void veuEpisodio(GfxRect th, float a) {
  float raio = NV_DETP_EP_RAIO / th.h;
  if (raio > 0.5f) raio = 0.5f;
  if (raio > 0.5f * th.w / th.h) raio = 0.5f * th.w / th.h;
  gfx_rect(th, 0, GFX_VEU_CARD, 0, 0, 0, raio, 0, 0, 0, a);
}

// Episode rating: small provider, value in the foreground and a dot in the
// accent color. The previous version was a gray rectangle with the whole phrase
// at the same hierarchy; it looked like a loose caption and not like a piece of
// data on the card.
static float desenhaNotaEpisodio(float x, float y, const char *fonte,
                                 int nota, float a) {
  char valor[12];
  float ar, ag, ab;
  TxtLinha lf, lv;
  GfxRect selo;
  float ponto = 6.0f, pad = 10.0f, gap = 7.0f;
  if (nota <= 0) return 0.0f;
  snprintf(valor, sizeof valor, ajustes_idioma_ingles() ? "%d.%d" : "%d,%d",
           nota / 10, nota % 10);
  lf = txt_linha(TXT_COND_MINI, fonte, 154, 159, 172, 255);
  lv = txt_linha(TXT_COND_CAPTION2, valor, 242, 245, 250, 255);
  selo = (GfxRect){ x, y, pad + ponto + gap + lf.w + gap + lv.w + pad, 28.0f };
  ajustes_acento(&ar, &ag, &ab);
  // Near-black background with a minimal wash of the accent: the mark stays
  // discreet over the photo and stops looking like a generic gray block.
  gfx_cor(selo, 0.5f, .055f + ar * .06f, .062f + ag * .06f,
          .078f + ab * .07f, .94f * a);
  gfx_cor((GfxRect){x + pad, y + (selo.h - ponto) * .5f, ponto, ponto},
          0.5f, ar, ag, ab, a);
  txt_desenhar_alpha(lf, x + pad + ponto + gap,
                     y + (selo.h - lf.h) * .5f + 1.0f, a);
  txt_desenhar_alpha(lv, x + pad + ponto + gap + lf.w + gap,
                     y + (selo.h - lv.h) * .5f, a);
  return selo.w + 12.0f;
}


// Episode card: 640x422, with the 640x414 thumbnail and ALL the text inside it,
// over the gradient. It is the structural difference from what was here before
// (thumbnail on top, text below, which is the Apple TV app).
// Trakt's per-episode rating from the extras table (0 = none).
static int notaTraktEp(const CatEp *ep) {
  if (!ep) return 0;
  for (int st = 0; st < extras_n_temporadas(); st++) {
    if (extras_temporada_numero(st) != ep->temporada) continue;
    for (int ei = 0; ei < extras_n_eps(st); ei++)
      if (extras_ep_numero(st, ei) == ep->episodio) return extras_ep_nota(st, ei);
    break;
  }
  return 0;
}

// The 1.6.1 clean card (see epLimpo). Same data and the same rules as the
// classic card below (no invented text, blurred unwatched, watched check,
// unaired badge, progress), laid out picture-first.
static void desenhaEpisodioLimpo(GfxRect r, int c, float f, float a, Uint32 agora) {
  const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
  const CatItem *serie = cat_item(idx);
  GfxRect th = { r.x, r.y, r.w, epThumbH() };
  float raioTh = 20.0f / th.h;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);

  // Focus: accent ring (+ the soft 1.6 glow when that setting is on).
  if (f > 0.01f) {
    if (ajustes_foco_brilho()) {
      float g = th.h * 0.14f;
      gfx_rect((GfxRect){ th.x - g, th.y - g, th.w + 2 * g, th.h + 2 * g }, 0,
               GFX_SOMBRA, 0, 0, 0, 0.5f, ar, ag, ab, 0.28f * f * a);
    }
    float k = 4.0f;
    gfx_cor((GfxRect){ th.x - k, th.y - k, th.w + 2 * k, th.h + 2 * k },
            (20.0f + k) / (th.h + 2 * k), ar, ag, ab, f * a);
  }

  const char *arte = (ep && ep->thumb[0]) ? ep->thumb
                     : (serie && serie->backdrop[0] ? serie->backdrop : NULL);
  GLuint t2 = arte ? tex_obter_larg(arte, th.w) : 0;
  if (!t2 && ep && ep->thumb[0] && arte == ep->thumb && tex_falhou(arte) && serie) {
    const char *reserva = serie->backdrop[0] ? serie->backdrop
                        : (serie->poster[0] ? serie->poster : NULL);
    GLuint t3 = reserva ? tex_obter_larg(reserva, th.w) : 0;
    if (t3) { arte = reserva; t2 = t3; }
  }
  float aArte = (c >= 0 && c < DET_REV_EP) ? revela_arte(&revEp[c], t2 != 0, agora) : 1.0f;
  int visto = ep && serie && serie->imdb[0] &&
              vistoep_estado(cat_id_fonte(serie), ep->temporada, ep->episodio) == 1;
  if (t2 && ajustes_desfocar_nao_assistidos() && !visto) {
    GLuint tb = gfx_desfocado(t2, arte);
    if (tb) t2 = tb;
    else { t2 = 0; arte = NULL; }
  }
  if (t2) {
    if (aArte < 0.999f) gfx_cor(th, raioTh, 0.10f, 0.10f, 0.11f, a);
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(th, t2, GFX_CARD, 0, 0, 0, raioTh, 0, 0, 0, a * aArte);
    gfx_tex_aspect_atual = 0.0f;
  } else if (arte && !tex_falhou(arte))
    gfx_esqueleto(th, raioTh, 0.10f, 0.10f, 0.11f, a);
  else gfx_cor(th, raioTh, 0.10f, 0.10f, 0.11f, a);

  const char *epNome = (ep && ep->nome[0])    ? ep->nome    : NULL;
  const char *epDur  = (ep && ep->duracao[0]) ? ep->duracao : NULL;
  const char *epData = (ep && ep->data[0])    ? ep->data    : NULL;
  const char *epSin  = (ep && ep->sinopse[0]) ? ep->sinopse : NULL;
  int epNum = ep ? ep->episodio : c + 1;

  // Progress of THIS episode (same 2..98% window as the classic card).
  int prog = 0;
  { const CatItem *ci = cat_item(idx);
    if (ci && ci->progresso > 0 && ep && ci->temporada == ep->temporada &&
        ci->episodio == ep->episodio) prog = ci->progresso; }
  int temBarra = prog > 2 && prog < 98;

  // FOCUSED CARD: the synopsis rises over the bottom of the picture, on the
  // card's own focus spring (alpha only, so the text raster is cached once).
  if (epSin && f > 0.01f) {
    gfx_rect(th, 0, GFX_VEU_CARD, 0, 0, 0, raioTh, 0, 0, 0, a * f);
    float ld = 28.0f, base = th.y + th.h - (temBarra ? 30.0f : 18.0f);
    float hs = txt_bloco(TXT_COND_CAPTION, epSin, 255, 255, 255, -1.0f, 0.0f,
                         th.w - 40.0f, ld, 0.0f, 3);
    txt_bloco(TXT_COND_CAPTION, epSin, 255, 255, 255, th.x + 20.0f, base - hs,
              th.w - 40.0f, ld, a * f * 0.95f, 3);
  }
  if (temBarra) {
    GfxRect tr = { th.x + 20.0f, th.y + th.h - 16.0f, th.w - 40.0f, 6.0f };
    gfx_cor(tr, 0.5f, 0, 0, 0, 0.55f * a);
    gfx_cor((GfxRect){ tr.x, tr.y, tr.w * (prog / 100.0f), tr.h }, 0.5f, ar, ag, ab, a);
  }
  if (visto) {
    float d = 32.0f;
    GfxRect selo = { th.x + th.w - d - 14.0f, th.y + 14.0f, d, d };
    gfx_cor(th, raioTh, 0.0f, 0.0f, 0.0f, 0.22f * a);
    gfx_cor(selo, 0.5f, 1, 1, 1, 0.92f * a);
    gfx_icone((GfxRect){ selo.x + 6.0f, selo.y + 6.0f, d - 12.0f, d - 12.0f }, "check",
              0.05f, 0.05f, 0.05f, a);
  }
  if (epNaoExibido(ep)) {
    const char *rot = epData ? i18n("ESTREIA") : i18n("NÃO EXIBIDO");
    TxtLinha l = txt_linha(TXT_COND_CAPTION2, rot, 20, 20, 20, 255);
    GfxRect sl = { th.x + 14.0f, th.y + 14.0f, l.w + 28.0f, 34.0f };
    gfx_cor(sl, 0.5f, 0.961f, 0.780f, 0.302f, a);
    txt_peso(l, sl.x + 14.0f, sl.y + (sl.h - l.h) * 0.5f, a, 1.0f);
  }

  // Below the picture: "3 · Name", then runtime, ratings and the date.
  float ty = th.y + th.h + 16.0f;
  { char linha[200];
    if (epNome) snprintf(linha, sizeof linha, "%d \xc2\xb7 %s", epNum, epNome);
    else snprintf(linha, sizeof linha, i18n("Episódio %d"), epNum);
    TxtLinha l = txt_linha_corta(TXT_COND_PLR_CORPO, linha, 255, 255, 255, 255, r.w);
    txt_peso(l, r.x, ty, a * (0.86f + 0.14f * f), 0.6f + 0.6f * f); }
  { float x = r.x, y = ty + 46.0f;
    if (epDur) {
      TxtLinha ld = txt_linha(TXT_COND_CAPTION2, epDur, 179, 179, 179, 255);
      txt_desenhar_alpha(ld, x, y, a); x += ld.w + 14.0f;
    }
    if (ep && serie && badge_imdb_visivel()) {
      int ni = imdbep_nota(serie->imdb, ep->temporada, ep->episodio);
      if (ni > 0) x += badge_imdb(x, y - 3, ni, 0, a) + 10.0f;
    }
    int nota = notaTraktEp(ep);
    if (nota > 0 && ajustes_mdblist_fonte(EX_TRAKT) && x + 140.0f < r.x + r.w)
      x += desenhaNotaEpisodio(x, y - 3, "Trakt", nota, a);
    if (epData) {
      const char *data = epData;
      size_t nData = strlen(epData);
      if (!ajustes_data_completa() && nData >= 4) data = epData + nData - 4;
      float disponivel = r.x + r.w - x - 8.0f;
      if (disponivel > 48) {
        TxtLinha lf = txt_linha_corta(TXT_COND_CAPTION2, data, 140, 140, 140, 255, disponivel);
        txt_desenhar_alpha(lf, r.x + r.w - lf.w, y, a);
      }
    } }
}

static void desenhaEpisodio(GfxRect r, int c, float f, float a, Uint32 agora) {
  const CatEp *ep = cat_episodio(idx, epAbsoluto(c));
  if (epLimpo()) { (void)ep; desenhaEpisodioLimpo(r, c, f, a, agora); return; }
  GfxRect th = { r.x, r.y, r.w, NV_DETP_EP_THUMB_H };
  float raioTh = NV_DETP_EP_RAIO / NV_DETP_EP_THUMB_H;

  // Focus: on the web it is a box-shadow on the THUMBNAIL, not on the card, and
  // there is no scale at all (`transform: none`). The color follows the chosen
  // accent — the fixed white ring made this row clash precisely when the rest of
  // the screen already followed the theme.
  if (f > 0.01f) {
    GfxRect anel = { th.x - NV_DETP_ANEL, th.y - NV_DETP_ANEL,
                     th.w + NV_DETP_ANEL * 2, th.h + NV_DETP_ANEL * 2 };
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(anel, raioTh, ar, ag, ab, f * a);
  }

  const CatItem *serie = cat_item(idx);
  const char *arte = (ep && ep->thumb[0]) ? ep->thumb
                     : (serie && serie->backdrop[0] ? serie->backdrop : NULL);
  GLuint t2 = arte ? tex_obter_larg(arte, th.w) : 0;
  // STILL THAT EXISTS NEITHER ON METAHUB NOR ON TMDB (One Piece from the 2nd
  // season on, 23/09): the card does not go gray, it takes the series'
  // background — the episode's number and name are already in the text on top.
  // The still keeps being requested above, so tex_cache's backoff tries again.
  if (!t2 && ep && ep->thumb[0] && arte == ep->thumb && tex_falhou(arte) && serie) {
    const char *reserva = serie->backdrop[0] ? serie->backdrop
                        : (serie->poster[0] ? serie->poster : NULL);
    GLuint t3 = reserva ? tex_obter_larg(reserva, th.w) : 0;
    if (t3) { arte = reserva; t2 = t3; }
  }
  float aArte = (c >= 0 && c < DET_REV_EP) ? revela_arte(&revEp[c], t2 != 0, agora) : 1.0f;
  // BLUR UNWATCHED (blurUnwatchedEpisodes, #133). The setting existed on the
  // screen and in the math and nothing read it — the card came out sharp on
  // every platform. "Unwatched" is everything the map does NOT assert as seen:
  // including the "don't know" (-1) of someone with no Trakt or whose history
  // has not yet arrived. Here the safe error is the opposite of the check:
  // blurring an episode the person has already seen costs nothing; showing
  // sharp what they asked to hide is the spoiler.
  if (t2 && ajustes_desfocar_nao_assistidos() &&
      !(ep && serie && serie->imdb[0] &&
        vistoep_estado(cat_id_fonte(serie), ep->temporada, ep->episodio) == 1)) {
    GLuint tb = gfx_desfocado(t2, arte);
    // Copy not yet generated (at most two per frame): the card's background, and
    // never the sharp art for a frame.
    if (tb) t2 = tb;
    else { t2 = 0; arte = NULL; }
  }
  if (t2) {
    if (aArte < 0.999f) gfx_cor(th, raioTh, 0.133f, 0.133f, 0.133f, a);
    gfx_tex_aspect_atual = tex_aspecto(arte);
    gfx_rect(th, t2, GFX_CARD, 0, 0, 0, raioTh, 0, 0, 0, a * aArte);
    gfx_tex_aspect_atual = 0.0f;
  } else if (arte && !tex_falhou(arte))
    gfx_esqueleto(th, raioTh, 0.133f, 0.133f, 0.133f, a);
  else gfx_cor(th, raioTh, 0.133f, 0.133f, 0.133f, a);
  veuEpisodio(th, a);

  // EPISODE ALREADY WATCHED, according to Trakt: dark mask over the thumbnail and
  // a check in the corner. The owner's request, and it solves a question the
  // list did not answer — where he stopped.
  //
  // The mask comes AFTER the text veil on purpose: it needs to cover the whole
  // thumbnail, including the part already darkened, otherwise the seen card and
  // the unseen one look alike right over the text.
  //
  // THE SOURCE IS THE MAP (vistoep), and no longer extras.c's matrix. It was the
  // defect the owner reported like this: "se eu desmarcar ou marcar como
  // assistido ele nao atualiza os cards". The watched menu writes to
  // vistoep_marcar_lote and this card read extras_ep_visto — two different
  // truths, and the one the person had just changed was not the one drawn.
  //
  // The warning was already written, in episodios.c, when the SHEET went through
  // the same fix: "desenhar de uma fonte e agir sobre outra faria a linha nao
  // mudar depois do gesto". The sheet was fixed, this copy was not — and nothing
  // pointed from one to the other.
  //
  // The matrix also only keeps the "yes": it does not distinguish "not seen"
  // from "don't know", and it silently cut off season 21 and episode 40.
  if (ep && serie && serie->imdb[0] &&
      vistoep_estado(cat_id_fonte(serie), ep->temporada, ep->episodio) == 1) {
    float d = 36.0f;
    GfxRect selo = { th.x + th.w - d - 16.0f, th.y + 16.0f, d, d };
    gfx_cor(th, raioTh, 0.0f, 0.0f, 0.0f, 0.22f * a);
    gfx_cor(selo, 0.5f, 1, 1, 1, 0.92f * a);
    // The check is the icon (art/icones/check.png, the same as the home card), no
    // longer two strokes made of stair-stepped little squares — at 36 px that was
    // the "low-resolution tick" of #74.
    gfx_icone((GfxRect){ selo.x + 7.0f, selo.y + 7.0f, d - 14.0f, d - 14.0f }, "check",
              0.05f, 0.05f, 0.05f, a);
  }

  // NO INVENTED FALLBACK. Here the four lines fell into a demonstration table
  // (name, duration, date and synopsis of "Shrinking"), so an episode with no
  // data did not appear empty: it appeared with ANOTHER SERIES' TEXT,
  // indistinguishable from real information. A missing field now stays missing,
  // and the drawing below already omits each piece that comes up empty.
  const char *epNome = (ep && ep->nome[0])    ? ep->nome    : NULL;
  const char *epDur  = (ep && ep->duracao[0]) ? ep->duracao : NULL;
  const char *epData = (ep && ep->data[0])    ? ep->data    : NULL;
  const char *epSin  = (ep && ep->sinopse[0]) ? ep->sinopse : NULL;
  int epNum = ep ? ep->episodio : c + 1;

  float tx = r.x + NV_DETP_EP_PAD;

  // The absence of a check does not assert that the history has arrived. Avoids
  // an invented "not watched" badge while Trakt is still being queried.

  // "EPISÓDIO n" badge: 43-tall box, radius 12, translucent dark background,
  // uppercase text.
  //
  // It went back to being "EPISÓDIO n" and not "T2E4". The short form came in
  // from an old capture by the owner, but the reference on the device writes
  // "EPISÓDIO 1" in full — and the argument that the short form "says which
  // season it is" does not hold up: the card only appears inside the chosen
  // season's tab, which is drawn right above it.
  { char cab[24];
    float xs = tx;
    snprintf(cab, sizeof cab, i18n("EPISÓDIO %d"), epNum);
    { TxtLinha l = txt_linha(TXT_COND_CAPTION2, cab, 255, 255, 255, 255);
      float w = l.w + NV_DETP_EP_SELO_PADX * 2;
      GfxRect s = { xs, r.y + NV_DETP_EP_SELO_Y, w, NV_DETP_EP_SELO_H };
      gfx_cor(s, 12.0f / NV_DETP_EP_SELO_H, 0.05f, 0.05f, 0.06f, 0.78f * a);
      txt_peso(l, s.x + NV_DETP_EP_SELO_PADX,
               s.y + (NV_DETP_EP_SELO_H - l.h) * 0.5f, a, 1.0f);
      xs += w + NV_DETP_EP_SELO_GAP; }

    // NOT YET AIRED: a second badge, glued to the first.
    //
    // WHY A FILLED AMBER BADGE and not a dimmed card: at 3 meters a difference
    // in opacity between neighboring cards does not read — and on this screen it
    // would also fight the focus ring, which is the other thing that changes a
    // card's brightness. A filled surface with dark text is the same focus
    // vocabulary as this codebase (DESIGN.md section 5), and amber #F5C74D is the
    // position that the data palette reserves for "attention without alarm" — it
    // is not red, which would say error, nor green, which would say ready.
    //
    // THE WORD DEPENDS ON WHAT THERE IS TO READ. With a date, the badge says only
    // "ESTREIA" and whoever carries the when is the date already drawn on the
    // right of the footer, in the SAME column as all the other cards — repeating
    // the date in here would be writing the same thing twice on the same card,
    // and the long version ("ESTREIA 24 DE SETEMBRO DE 2026") goes past 350 px
    // and fights the number badge inside the 576 of text. Without a date there
    // is nothing on the right for "ESTREIA" to point to, and then the badge has
    // to be self-sufficient: "NÃO EXIBIDO".
    if (epNaoExibido(ep)) {
      const char *rot = epData ? i18n("ESTREIA") : i18n("NÃO EXIBIDO");
      TxtLinha l = txt_linha(TXT_COND_CAPTION2, rot, 20, 20, 20, 255);
      float w = l.w + NV_DETP_EP_SELO_PADX * 2;
      GfxRect s = { xs, r.y + NV_DETP_EP_SELO_Y, w, NV_DETP_EP_SELO_H };
      gfx_cor(s, 12.0f / NV_DETP_EP_SELO_H, 0.961f, 0.780f, 0.302f, a);
      // Same extra weight as the neighboring badge: they are the same typographic
      // piece, and dark text on a light surface already looks thicker than it is
      // (text.c's optical rule), so 1.0 is the ceiling here.
      txt_peso(l, s.x + NV_DETP_EP_SELO_PADX,
               s.y + (NV_DETP_EP_SELO_H - l.h) * 0.5f, a, 1.0f);
    } }

  // Title: 32/800. The 800 does not exist in the embedded family and the 32 only
  // exists in Regular in the style table, so it comes from three passes.
  // With no episode name, "Episodio N" — which is a TRUE label, deduced from the
  // number, and not the title of another series.
  { char reserva[32];
    const char *nome = epNome;
    if (!nome) { snprintf(reserva, sizeof reserva, i18n("Episódio %d"), epNum);
                 nome = reserva; }
    TxtLinha l = txt_linha_corta(TXT_COND_PLR_CORPO, nome, 255, 255, 255, 255,
                                 NV_DETP_EP_TEXTO_W);
    txt_peso(l, tx, r.y + NV_DETP_EP_TIT_Y, a, 1.4f); }

  // Synopsis: three lines, like the reference, with block truncation.
  // With no synopsis the space
  // stays empty: better a card with less text than a card with wrong text.
  if (epSin)
    txt_bloco(TXT_COND_DET_SIN, epSin, 255, 255, 255, tx, r.y + NV_DETP_EP_SIN_Y,
              NV_DETP_EP_TEXTO_W, NV_DETP_EP_LD_SIN, a * 0.9f, 3);

  // Meta: clock + duration + date, 20/400 rgb(179,179,179), with 38 of slack
  // between the two blocks.
  { float x = tx, y = r.y + NV_DETP_EP_META_Y;
    // 28x28 clock. The web glyph is a FILLED disc in rgb(179,179,179) with the
    // hands CUT OUT — the SVG's `path` cuts the hand's L out of the disc. Here
    // the cut-out is done by painting the hands black on top: at that point of
    // the thumbnail the veil is already at 0.95, so what would be behind the cut
    // is practically black. Drawing the hands in the SAME color as the disc, as
    // it was, makes them vanish and leaves only a gray dot.
    // The clock only enters WITH the duration beside it. Alone it is not an icon,
    // it is a label with no value: a loose gray disc in the card's corner, which
    // reads as a drawing defect.
    if (epDur) {
      float cx = x + NV_DETP_EP_ICONE * 0.5f, cy = y + NV_DETP_EP_ICONE * 0.5f;
      GfxRect aro = { x, y, NV_DETP_EP_ICONE, NV_DETP_EP_ICONE };
      GfxRect pv = { cx - 1.5f, cy - 8, 3, 9.5f };
      GfxRect ph = { cx - 1.5f, cy - 1.5f, 8, 3 };
      gfx_rect(aro, 0, GFX_ANEL, 0, 2.0f / NV_DETP_EP_ICONE, 0, 0.5f,
               0.76f, 0.77f, 0.79f, a);
      gfx_cor(pv, 0.0f, 0.76f, 0.77f, 0.79f, a);
      gfx_cor(ph, 0.0f, 0.76f, 0.77f, 0.79f, a);
      x += NV_DETP_EP_ICONE + 8.0f;
      { TxtLinha ld = txt_linha(TXT_COND_CAPTION2, epDur, 179, 179, 179, 255);
        txt_desenhar_alpha(ld, x, y, a); x += ld.w + 16; }
    }
    // Extras provides the Trakt rating per episode, not IMDb. Never use
    // the series' rating or another provider's badge in this footer.
    int nota = 0;
    if (ep) for (int st = 0; st < extras_n_temporadas(); st++) {
      if (extras_temporada_numero(st) != ep->temporada) continue;
      for (int ei = 0; ei < extras_n_eps(st); ei++)
        if (extras_ep_numero(st, ei) == ep->episodio) {
          nota = extras_ep_nota(st, ei); break;
        }
      break;
    }
    // IMDb first: the rating most people know (Roro, 2026-12-06). Real IMDb
    // per-episode rating from imdbep.h, in the yellow IMDb badge.
    if (ep && serie && badge_imdb_visivel()) {
      int ni = imdbep_nota(serie->imdb, ep->temporada, ep->episodio);
      if (ni > 0) x += badge_imdb(x, y - 3, ni, 0, a) + 12.0f;
    }
    if (nota > 0 && ajustes_mdblist_fonte(EX_TRAKT))
      x += desenhaNotaEpisodio(x, y - 3, "Trakt", nota, a);
    // The TMDB vote goes in BESIDE Trakt's, in the same compact badge
    // (issue #87). They are different sources — the label says which is which,
    // and an episode may have one, the other or both.
    if (ep && ep->nota > 0 && ajustes_mdblist_fonte(EX_TMDB))
      x += desenhaNotaEpisodio(x, y - 3, "TMDB", ep->nota, a);
    // The DATE goes to the right of the card, as in the reference: the left keeps
    // only the duration, and the two stop competing for the same running line.
    if (epData) {
      const char *data = epData;
      size_t nData = strlen(epData);
      if (!ajustes_data_completa() && nData >= 4) data = epData + nData - 4;
      float disponivel = r.x + r.w - NV_DETP_EP_PAD - x;
      if (disponivel > 48) {
        TxtLinha lf = txt_linha_corta(TXT_COND_CAPTION2, data, 179, 179, 179, 255, disponivel);
        txt_desenhar_alpha(lf, r.x + r.w - NV_DETP_EP_PAD - lf.w, y, a);
      }
    } }

  // Progress bar: 576x8, 16px from the bottom of the thumbnail, track
  // rgba(0,0,0,0.45) and fill rgb(158,158,158). It only shows between 2% and
  // 98% — the same range as the web, and what keeps a just-started episode
  // from getting a zero-width bar.
  { int prog = 0;
    const CatItem *ci = cat_item(idx);
    if (ci && ci->progresso > 0 && ep && ci->temporada == ep->temporada &&
        ci->episodio == ep->episodio) prog = ci->progresso;
    if (prog > 2 && prog < 98) {
      GfxRect tr = { tx, r.y + NV_DETP_EP_BARRA_Y, NV_DETP_EP_TEXTO_W,
                     NV_DETP_EP_BARRA_H };
      GfxRect at = { tr.x, tr.y, tr.w * (prog / 100.0f), tr.h };
      gfx_cor(tr, 0.5f, 0, 0, 0, 0.45f * a);
      gfx_cor(at, 0.5f, 0.62f, 0.62f, 0.62f, a);
    } }
}

// Info tabs: plain text, no pill. The chosen (or focused) one in white, the
// others in #808080; the "|" divider is 32/700 #808080. Focus on the web is
// `transform: scale(1.03)` — the only place on this screen that scales.
static void desenhaAbaInfo(float x, float y, int i, float f, float a) {
  int sel = (i == abaInfo);
  // 1.6: real tabs. Two cached rasters (grey rest, white chosen/focused)
  // crossfaded, plus an accent underline that grows with the selection spring.
  if (ajustes_estilo16()) {
    float s = (i >= 0 && i < 8) ? abaSelA[i] : (float)sel;
    float claro = s > f ? s : f;
    TxtLinha lc = txt_linha(TXT_COND_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], 140, 140, 140, 255);
    TxtLinha lb = txt_linha(TXT_COND_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], 255, 255, 255, 255);
    float ty = y + (NV_DETP_ABA_H - lb.h) * 0.5f;
    // FOCUSED = a solid white pill with dark ink (the top bar's focus), which
    // the merely CHOSEN tab never has: it keeps only the accent underline.
    if (f > 0.01f) {
      GfxRect pil = { x - 20.0f, y + (NV_DETP_ABA_H - 50.0f) * 0.5f, lb.w + 40.0f, 50.0f };
      botao_luz(pil, f, a);
      gfx_cor(pil, 0.5f, 1, 1, 1, 0.96f * f * a);
    }
    claro *= 1.0f - f;
    if (claro < 0.999f && f < 0.999f) txt_peso(lc, x, ty, a * (1.0f - claro) * (1.0f - f), 0.5f);
    if (claro > 0.001f) txt_peso(lb, x, ty, a * claro, 0.9f);
    if (f > 0.001f) {
      TxtLinha le = txt_linha(TXT_COND_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], 18, 18, 20, 255);
      txt_peso(le, x, ty, a * f, 0.9f);
    }
    s *= 1.0f - f;
    if (s > 0.01f) {
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      float uw = lb.w * (0.4f + 0.6f * s);
      gfx_cor((GfxRect){ x + (lb.w - uw) * 0.5f, y + NV_DETP_ABA_H + 6.0f, uw, 4.0f },
              0.5f, ar, ag, ab, a * s);
    }
    return;
  }
  int base = sel ? 255 : 128;
  int cor = (int)(base + (255 - base) * f);
  TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, ABA_ROTULO[abaIdDe(i)], cor, cor, cor, 255);
  txt_peso(l, x, y + (NV_DETP_ABA_H - l.h) * 0.5f, a, 0.5f + f * 0.6f);
}

// Cast: round 140 avatar ALIGNED LEFT in the 220 card (not centered, which
// was the previous design), name 26/500 rgb(179,179,179) and role 21/400
// rgb(128,128,128) below it.
// --- TRAILER card ------------------------------------------------------------
//
// 520x292 thumbnail with radius 24, play badge in the center, name below and
// the type in gray. The thumbnail comes from img.youtube.com by a predictable
// URL, and tex_obter downloads and caches it on its own — there is no network
// code here.
//
// It is focusable and OK opens the video in the platform's native app: the
// webOS browser (luna-send), a Tizen tab (window.open) or the desktop browser
// (open).
//
// FOCUS (23/09/2026, the owner: "today it doesn't show what is selected"): the
// ring in the highlight color around the THUMBNAIL, the same as the episode
// card right above on the page — it is the same kind of card (video with a
// caption below), so the focus has to be the same. `f` is the section's focus
// animation (animFoco).
static void desenhaTrailer(float x, float y, int c, float f, float a) {
  const char *mini = extras_trailer_miniatura(c);
  GfxRect v = { x, y, NV_DETF_TR_W, NV_DETF_TR_VIDEO_H };
  float raio = NV_DETF_TR_RAIO / NV_DETF_TR_VIDEO_H;   // fracao do MENOR lado
  GLuint tex = (mini && mini[0]) ? tex_obter_larg(mini, NV_DETF_TR_W) : 0;

  if (f > 0.01f) {
    GfxRect anel = { v.x - NV_DETP_ANEL, v.y - NV_DETP_ANEL,
                     v.w + NV_DETP_ANEL * 2, v.h + NV_DETP_ANEL * 2 };
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(anel, raio, ar, ag, ab, f * a);
  }

  if (tex) {
    gfx_tex_aspect_atual = tex_aspecto(mini);
    gfx_rect(v, tex, GFX_CARD, 0, 0, 0, raio, 1, 1, 1, a);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    gfx_cor(v, raio, 0.13f, 0.13f, 0.13f, a);
  }

  // Play badge: dark disc and the triangle on top, centered on the thumbnail.
  { float d = NV_DETF_TR_PLAY_D;
    GfxRect disco = { x + (NV_DETF_TR_W - d) * 0.5f,
                      y + (NV_DETF_TR_VIDEO_H - d) * 0.5f, d, d };
    GfxRect tri   = { disco.x + d * 0.34f, disco.y + d * 0.28f,
                      d * 0.36f, d * 0.44f };
    gfx_cor(disco, 0.5f, 0.0f, 0.0f, 0.0f, a * 0.48f);
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, 1, 1, 1, a); }

  { TxtLinha ln = txt_linha_corta(TXT_COND_ROW_TITULO, extras_trailer_nome(c),
                                  245, 248, 255, 255, NV_DETF_TR_W);
    txt_desenhar_alpha(ln, x, y + NV_DETF_TR_NOME_DY, a); }
  { TxtLinha lt = txt_linha(TXT_COND_CAPTION2, "YouTube", 179, 179, 179, 255);
    txt_desenhar_alpha(lt, x, y + NV_DETF_TR_TIPO_DY, a * 0.9f); }
}

// --- "Movie Details" table ("Detalhes do Filme") ----------------------------
//
// Two columns: key in gray on the left, value in white in a FIXED column.
// The value column does not follow the key width — if it did, each row
// would start at a different x and the table would look jagged. 1px divider
// under every row but the last, as in the reference.
//
// It receives `f` only to know whether the section is focused: the table has
// no item-by-item focus, so focus on it is the section itself, and the
// highlight is subtle on purpose — there is nothing to choose here, only
// something to read.
static void desenhaDetalhes(float x, float y, float f, float a) {
  LinhaDet l[NV_DETF_DET_MAXL];
  int n = montarDetalhes(l, NV_DETF_DET_MAXL), i;
  for (i = 0; i < n; i++) {
    float ly = y + i * NV_DETF_DET_LINHA;
    float yc = ly + NV_DETF_DET_LINHA * 0.5f;
    TxtLinha lk = txt_linha(TXT_COND_DET_META2, l[i].chave, 150, 154, 163, 255);
    TxtLinha lv = txt_linha_corta(TXT_COND_DET_META, l[i].valor, 235, 238, 245, 255,
                                  NV_DETF_DET_W - NV_DETF_DET_CHAVE_W);
    txt_desenhar_alpha(lk, x, yc - lk.h * 0.5f, a * 0.9f);
    txt_desenhar_alpha(lv, x + NV_DETF_DET_CHAVE_W, yc - lv.h * 0.5f, a);
    if (i < n - 1) {
      GfxRect d = { x, ly + NV_DETF_DET_LINHA - 1.0f, NV_DETF_DET_W, 1.0f };
      gfx_cor(d, 0.0f, 1, 1, 1, a * (0.10f + 0.06f * f));
    }
  }
}

static void desenhaElenco(float x, float y, int c, float f, float a) {
  const CatItem *ci = cat_item(idx);
  const char *nome = NULL, *papel = NULL, *foto = NULL;
  if (ci && c < ci->nElenco) {
    nome = ci->elenco[c].nome;
    papel = ci->elenco[c].papel;
    if (ci->elenco[c].foto[0]) foto = ci->elenco[c].foto;
  }
  if (ci && ci->nElenco > 0 && c >= ci->nElenco) return;
  // NO CAST, NO INVENTED CAST. There used to be a hardcoded fallback
  // (`ELENCO[c % N_ELENCO]`) that filled the row with the cast of
  // "Shrinking" — and the result was Spider-Man crediting Jason Segel and
  // Harrison Ford, looking like real data. Same defect as the "14" that was
  // hardcoded in descoberta.c: demo value shown as information.
  //
  // The row doesn't even get here without data, because secaoN returns 0 (and
  // focus_mover skips an empty row). This `return` is the second lock.
  if (!nome || !nome[0]) return;

  GfxRect av = { x, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
  // 1.6: the focused member LIFTS and grows a little, with the soft accent
  // glow of the Home cards, and the name turns white: same focus language as
  // everywhere else, so the cast row reads as "here" at a glance.
  if (ajustes_estilo16() && f > 0.001f) {
    float g = NV_DETP_EL_AVATAR * 0.06f * f;
    av = (GfxRect){ x - g, y - g - 10.0f * f, NV_DETP_EL_AVATAR + 2 * g, NV_DETP_EL_AVATAR + 2 * g };
    if (ajustes_foco_brilho()) {
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      float h = av.h * 0.22f;
      gfx_rect((GfxRect){ av.x - h, av.y - h, av.w + 2 * h, av.h + 2 * h }, 0, GFX_SOMBRA,
               0, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
    }
  }
  if (f > 0.01f) {
    GfxRect anel = { av.x - NV_DETP_ANEL, av.y - NV_DETP_ANEL,
                     av.w + NV_DETP_ANEL * 2, av.h + NV_DETP_ANEL * 2 };
    float ar, ag, ab;
    ajustes_acento(&ar, &ag, &ab);
    gfx_cor(anel, 0.5f, ar, ag, ab, f * a);
  }
  GLuint t2 = foto ? tex_obter_larg(foto, NV_DETP_EL_AVATAR) : 0;
  if (t2) {
    gfx_tex_aspect_atual = tex_aspecto(foto);
    // GFX_AVATAR does the cover and the radial mask in the same pass. GFX_CARD
    // rounded the rectangle but kept the poster framing logic — strips were
    // left over and the photo did not fill the whole circle.
    gfx_rect(av, t2, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0.0f;
  } else {
    // Without a photo, the initial on #222 (#303030 when focused) — which is what
    // the web does with `.movie-cast-avatar-fallback`.
    float lum = 0.133f + 0.055f * f;
    gfx_cor(av, 0.5f, lum, lum, lum, a);
    char ini[5] = {0};
    for (int k = 0; k < 4 && nome[k] && (unsigned char)nome[k] >= 0x20; k++) {
      ini[k] = nome[k];
      if ((nome[k] & 0xC0) != 0x80) { if (k) { ini[k] = 0; break; } }
    }
    TxtLinha li = txt_linha(TXT_COND_TITULO3, ini, 210, 212, 220, 255);
    txt_desenhar_alpha(li, av.x + (av.w - li.w) * 0.5f,
                       av.y + (av.h - li.h) * 0.5f, a * 0.9f);
  }
  float yn = y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY;
  TxtLinha ln = txt_linha_corta(TXT_COND_CALLOUT, nome, 179, 179, 179, 255, NV_DETP_EL_W);
  if (ajustes_estilo16() && f > 0.001f) {
    TxtLinha lw = txt_linha_corta(TXT_COND_CALLOUT, nome, 255, 255, 255, 255, NV_DETP_EL_W);
    txt_desenhar_alpha(ln, x, yn, a * (1.0f - f));
    txt_desenhar_alpha(lw, x, yn, a * f);
  } else
  txt_desenhar_alpha(ln, x, yn, a);
  if (papel && papel[0]) {
    TxtLinha lp = txt_linha_corta(TXT_COND_CAPTION2, papel, 128, 128, 128, 255,
                                  NV_DETP_EL_W);
    txt_desenhar_alpha(lp, x, yn + NV_DETP_EL_PAPEL_DY, a * 0.95f);
  }
}

// "Avaliacoes" (Ratings) tab. On the web (metaDetailsScreen.js:3699) there are
// two cards side by side, IMDb and TMDB: .movie-rating-card of 160x120, radius
// 14, background rgba(18,23,31,.9) with a 1px border at 16%, 56x28 logo on top
// and the value in 34/800 below; when the data is missing the card shows "-".
//
// NOTED DIVERGENCE: for a SERIES the web swaps this for a ratings panel PER
// EPISODE (renderSeriesRatingsPanel), with a season selector. This port has
// no per-episode rating in any source — Cinemeta does not return it — so a
// series shows the same two cards as a movie. It is not the web's screen; it
// is what the data allows, and showing two correct cards is better than an
// empty grid.
#define AVAL_CARD_W  160.0f
#define AVAL_CARD_H  120.0f
#define AVAL_CARD_GAP 16.0f
// 1px outline at 16%, in four strips: there is no border helper in gfx and
// this same drawing serves both the rating card and the comment card.
// `raio` in PIXELS; the conversion to the fraction of the shorter side that
// gfx expects is done here. Passing 14 directly (the CSS radius) saturated the
// SDF and the card came out with square corners — the gfx value is a
// fraction, not pixels.
// POSTER RADIUS, as a fraction of the shorter side — the shader's SDF is
// normalized.
//
// It exists because five places in this file did `NV_RAIO_CARD / largura`, and
// NV_RAIO_CARD IS ALREADY A FRACTION (0.055). Dividing again by the width gave
// ~0.0003, i.e. a square corner: that is why the "Recomendações" posters
// and the filmography photos came out square while the home ones were
// rounded. The value comes from the same `posterCardCornerRadiusDp` as the
// home, so both screens have the same corner.
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced:
// in FS_SDF (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and
// `b = vec2(0.5*asp, 0.5) - r`, i.e. the vertical half-extent is always 0.5
// and `r` is measured against it. Dividing by the SHORTER SIDE, as it was
// here, is only right for a rectangle wider than tall; on a (portrait) poster
// the shorter side is the WIDTH, and asking for 24/width over a greater height
// asked for a much tighter corner than the 24 px the comment claimed to
// guarantee. The cap is half the WIDTH measured on the same scale, otherwise a
// rectangle wider than tall ends up with a square corner horizontally and a
// round one vertically.
static float raioCartaz(float w, float h) {
  if (h <= 0.0f) return NV_RAIO_CARD;
  { float r = ajustes_raio_poster_px() / h;
    float teto = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > teto)  r = teto;
    return r; }
}

// `raio` arrives in PIXELS and leaves as a fraction of the HEIGHT, for the
// same reason written in raioCartaz: the SDF's `r` is measured against the
// half-height. Here the rectangle is lying down, so the shorter side was the
// height and the old formula gave the same result by accident — what was
// missing was the cap by width.
static void moldura(GfxRect r, float raio, float a) {
  float teto = r.h > 0.0f ? 0.5f * r.w / r.h : 0.5f;
  raio = r.h > 0.0f ? raio / r.h : 0.0f;
  if (raio > 0.5f) raio = 0.5f;
  if (raio > teto) raio = teto;
  // TINTED DARK SURFACE, one step above the background. The #2D2D2D gray of the
  // first version competed with the graphics and made this tab look like a
  // separate modal; the near-black navy keeps the hierarchy without turning
  // into a slab.
  gfx_cor(r, raio, 0.082f, 0.094f, 0.118f, 0.92f * a);
  // NO OUTLINE. There used to be a white ring at 14% here that existed to
  // "close" the card over the background art — the owner had it removed on
  // 16/09 ("remove this outline here too"), and it went against the rule: on
  // this screen an outline only appears where filling is impossible, and here
  // the #151820 fill already separates the card from the background by itself.
}

// Rating card: the BRAND on top and the value below, like the web's
// .movie-rating-card (logo 56x28, value 34/800). The brands are the web app's
// own files converted to PNG in art/marcas — drawing a colored rectangle with
// the initials, which is what was here, looks like a sketch next to
// components that use real art.
static void cartaoNota(float x, float y, const char *marca, const char *valor,
                       float a) {
  GfxRect card = { x, y, AVAL_CARD_W, AVAL_CARD_H };
  const char *cam = marca;
  GLuint t;
  moldura(card, 14.0f, a);
  t = tex_obter(cam);
  { TxtLinha lv = txt_linha(TXT_COND_TITULO3, valor, 245, 248, 255, 255);
    float hLogo = 28.0f, hBloco = hLogo + 12.0f + lv.h;
    float yb = y + (AVAL_CARD_H - hBloco) * 0.5f;
    if (t) {
      float ap = tex_aspecto(cam);
      float w;
      if (ap <= 0.0f) ap = 2.0f;
      w = hLogo * ap;
      if (w > 96.0f) { w = 96.0f; hLogo = w / ap; }
      { GfxRect rl = { x + (AVAL_CARD_W - w) * 0.5f, yb, w, hLogo };
        // GFX_CARD and not GFX_TEXTO: text mode paints the shape with the given
        // COLOR and throws away the texture's RGB — the IMDb logo would come out
        // as a white silhouette. Here the brand has to keep its color.
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect(rl, t, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, a); }
    }
    txt_desenhar_alpha(lv, x + (AVAL_CARD_W - lv.w) * 0.5f, yb + 28.0f + 12.0f, a);
  }
}

// The ROW of ratings, in the web's order: trakt, imdb, tmdb, tomatoes,
// audience, metacritic, letterboxd. Only a source that HAS a rating gets in —
// the web does the same (`.filter(([,,value]) => value != null)`), and a row
// of "-" tells nothing. IMDb comes from the catalog when mdbList did not
// answer for it.
// EPISODE RATING CHIP. The colors and ranges are the web's
// (ratingToneClass, metaDetailsScreen.js:912, and the
// .series-episode-rating-chip.* rules): >=9 excellent, >=8 great, >=7.5 good,
// >=7 mixed, >=6 bad, >0 awful. The number is the Trakt rating, not IMDb's.
static void corDaNota(int notaDec, float *r, float *g, float *b, float *tx) {
  serieaud_cor_nota(notaDec, r, g, b, tx);
}


// SERIES panel: THE WHOLE SHOW AT A GLANCE (1.5.108, Roro 2026-12-09: "only
// shows one season at a time ... a way to see an overview of the scores across
// the whole show"). A season x episode heatmap: one row per season, one cell
// per episode, colored with the shared rating palette, the number written in
// the cell when the cell is wide enough, and the season's average on the left.
// The chosen season (ratTemp, left/right) is outlined; the bar chart below
// shows that season in detail, so even a show too long for numbers in the
// cells (South Park) reads exactly one row down.
//
// COST, counted: one draw per cell plus one per number. Values are read through
// a cache refreshed every HM_REFRESCO_MS instead of every frame (each read is a
// mutex + table scan in imdbep.c), and at most HM_LINHAS_MAX seasons are drawn,
// a window that follows the chosen one.
#define HM_LINHAS_MAX  8
#define HM_CEL_H       46.0f
#define HM_GAP          5.0f
#define HM_ROT_W      150.0f
#define HM_CAB_H       50.0f
#define HM_RODAPE_H    38.0f
#define HM_REFRESCO_MS 500

static short hmNota[EX_TEMP_MAX][EX_EP_MAX];
static int   hmImdb, hmIdx = -1, hmNt;
static Uint32 hmQuando;

static void hmJanela(int nt, int *primeira, int *nv) {
  int p = 0, v = nt < HM_LINHAS_MAX ? nt : HM_LINHAS_MAX;
  if (nt > v) {
    p = ratTemp - v / 2;
    if (p > nt - v) p = nt - v;
    if (p < 0) p = 0;
  }
  *primeira = p; *nv = v;
}

static float hmAltura(void) {
  int nt = extras_n_temporadas(), p, nv;
  if (nt <= 0) return 0.0f;
  hmJanela(nt, &p, &nv);
  return HM_CAB_H + nv * (HM_CEL_H + HM_GAP) - HM_GAP + HM_RODAPE_H;
}

static void hmAtualizar(void) {
  int nt = extras_n_temporadas(), p, nv, t, i;
  Uint32 agora = SDL_GetTicks();
  if (nt > EX_TEMP_MAX) nt = EX_TEMP_MAX;
  if (hmIdx == idx && hmNt == nt && agora - hmQuando < HM_REFRESCO_MS) return;
  hmIdx = idx; hmNt = nt; hmQuando = agora; hmImdb = 0;
  hmJanela(nt, &p, &nv);
  // Only the visible window is read, so a 27-season show asks IMDb for the
  // seasons on screen (three at a time, imdbep's own limit), not all of them.
  for (t = p; t < p + nv; t++) {
    int ne = extras_n_eps(t);
    if (ne > EX_EP_MAX) ne = EX_EP_MAX;
    for (i = 0; i < ne; i++) {
      int fi = 0;
      hmNota[t][i] = (short)notaEpGrafico(t, i, &fi);
      hmImdb |= fi;
    }
  }
}

static void desenhaNotasEpisodio(float x, float y, float a) {
  int nt = extras_n_temporadas(), t, i, primeira, nv, maxEps = 1;
  float cw, gx = x + HM_ROT_W, gw = NV_TELA_W - NV_DETP_X - gx;
  int numeros;
  char txt[48];
  if (nt > EX_TEMP_MAX) nt = EX_TEMP_MAX;
  if (ratTemp >= nt) ratTemp = 0;
  hmAtualizar();
  hmJanela(nt, &primeira, &nv);
  for (t = 0; t < nt; t++) {
    int ne = extras_n_eps(t);
    if (ne > maxEps) maxEps = ne;
  }
  if (maxEps > EX_EP_MAX) maxEps = EX_EP_MAX;
  cw = (gw + HM_GAP) / (float)maxEps - HM_GAP;
  if (cw > 84.0f) cw = 84.0f;
  if (cw < 6.0f) cw = 6.0f;
  numeros = cw >= 44.0f;

  // HEADER: whose ratings + the palette legend, right-aligned to the grid.
  { const CatItem *ci = cat_item(idx);
    int aviso = !hmImdb && ajustes_notas_grafico_imdb();
    const char *cab = hmImdb ? "Notas do IMDb · série inteira"
                    : !aviso ? "Notas do Trakt · série inteira"
                    : (ci && imdbep_carregando(ci->imdb, extras_temporada_numero(ratTemp)))
                      ? "Carregando notas do IMDb… mostrando as do Trakt"
                      : "Notas do IMDb indisponíveis — mostrando as do Trakt";
    TxtLinha l = aviso ? txt_linha(TXT_COND_DET_META2, i18n(cab), 245, 190, 70, 255)
                       : txt_linha(TXT_COND_DET_META2, i18n(cab), 200, 202, 210, 255);
    static const int LEG[] = { 90, 85, 80, 70, 60, 50, 40 };
    static const char *const LEGT[] = { "9+", "8.5+", "8+", "7+", "6+", "5+", "<5" };
    float lx = NV_TELA_W - NV_DETP_X, ly = y + 4.0f;
    int k;
    txt_desenhar_alpha(l, x, y + 4.0f, a);
    for (k = 6; k >= 0; k--) {
      float cr, cg, cb, tx;
      TxtLinha lt = txt_linha(TXT_COND_CW_BADGE, LEGT[k], 170, 173, 182, 255);
      lx -= lt.w;
      txt_desenhar_alpha(lt, lx, ly + (l.h - lt.h) * 0.5f, a);
      lx -= 8.0f + 18.0f;
      corDaNota(LEG[k], &cr, &cg, &cb, &tx);
      gfx_cor((GfxRect){ lx, ly + (l.h - 18.0f) * 0.5f, 18.0f, 18.0f }, 0.25f,
              cr, cg, cb, a);
      lx -= 18.0f;
    } }

  y += HM_CAB_H;
  for (t = primeira; t < primeira + nv; t++) {
    int ne = extras_n_eps(t), soma = 0, q = 0, sel = (t == ratTemp);
    float ry = y + (t - primeira) * (HM_CEL_H + HM_GAP);
    if (ne > maxEps) ne = maxEps;
    for (i = 0; i < ne; i++) if (hmNota[t][i] > 0) { soma += hmNota[t][i]; q++; }
    // Row label: "S2" and the season average in its own color.
    { int c = sel ? 255 : 190;
      TxtLinha ls;
      snprintf(txt, sizeof txt, i18n("T%d"), extras_temporada_numero(t));
      ls = txt_linha(TXT_COND_PAINEL_ITEM, txt, c, c, c + (sel ? 0 : 6), 255);
      txt_desenhar_alpha(ls, x, ry + (HM_CEL_H - ls.h) * 0.5f, a);
      if (q > 0) {
        int med = (soma + q / 2) / q;
        float cr, cg, cb, tx;
        GfxRect pm = { x + 54.0f, ry + 7.0f, 70.0f, HM_CEL_H - 14.0f };
        corDaNota(med, &cr, &cg, &cb, &tx);
        gfx_anel(pm, 0.5f, 2.0f, cr, cg, cb, a);
        snprintf(txt, sizeof txt, "%.1f", med / 10.0);
        { TxtLinha lm = txt_linha(TXT_COND_CW_BADGE, txt, 240, 242, 246, 255);
          txt_desenhar_alpha(lm, pm.x + (pm.w - lm.w) * 0.5f,
                             pm.y + (pm.h - lm.h) * 0.5f, a); }
      } }
    for (i = 0; i < ne; i++) {
      int nd = hmNota[t][i];
      float cx = gx + i * (cw + HM_GAP), cr, cg, cb, tx;
      GfxRect c = { cx, ry, cw, HM_CEL_H };
      corDaNota(nd, &cr, &cg, &cb, &tx);
      gfx_cor(c, (cw < 16.0f ? cw * 0.3f : 7.0f) / HM_CEL_H, cr, cg, cb,
              a * (nd > 0 ? 1.0f : 0.8f));
      if (numeros) {
        int k = (int)(tx * 255.0f);
        TxtLinha lv;
        if (nd > 0) snprintf(txt, sizeof txt, "%.1f", nd / 10.0);
        else        snprintf(txt, sizeof txt, "–");
        lv = txt_linha(TXT_COND_PAINEL_ITEM, txt, k, k, k, 255);
        txt_desenhar_alpha(lv, cx + (cw - lv.w) * 0.5f,
                           ry + (HM_CEL_H - lv.h) * 0.5f, a);
      }
    }
    // The chosen season: a white outline around its whole row.
    if (sel && ne > 0) {
      GfxRect o = { gx - 6.0f, ry - 5.0f, ne * (cw + HM_GAP) - HM_GAP + 12.0f,
                    HM_CEL_H + 10.0f };
      gfx_anel(o, 12.0f / o.h, 3.0f, 1.0f, 1.0f, 1.0f, a * 0.95f);
    }
  }
  // FOOTER: episode numbers would not fit per cell on long shows, so the
  // footer says how to read and move instead.
  { float fy = y + nv * (HM_CEL_H + HM_GAP) + 6.0f;
    char pe[160];
    if (nt > nv)
      snprintf(pe, sizeof pe, i18n("Temporadas %d–%d de %d  ·  esquerda/direita escolhe a temporada do gráfico abaixo"),
               extras_temporada_numero(primeira),
               extras_temporada_numero(primeira + nv - 1), nt);
    else
      snprintf(pe, sizeof pe, "%s", i18n("Colunas = episódios  ·  esquerda/direita escolhe a temporada do gráfico abaixo"));
    { TxtLinha l = txt_linha(TXT_COND_DET_META2, pe, 150, 153, 162, 255);
      txt_desenhar_alpha(l, x, fy, a); } }
}

static void desenhaAvaliacoes(float x, float y, float a) {
  int i, col = 0;
  for (i = 0; i < EX_NFONTES; i++) {
    int v = extras_nota(i);
    char txt[8];
    // Without mdbList the IMDb still comes from the catalog, which stores 0..100;
    // in the vector the scale is "raw x 10", and for imdb the raw is 0..10.
    if (i == EX_IMDB && ajustes_mdblist_fonte(EX_IMDB)) {
      // IMDb's own daily file first (1.6.14), mdbList's copy only without it.
      const CatItem *cx = cat_item(idx);
      int d = cx ? imdbep_nota_titulo(cx->imdb) : 0;
      if (d > 0) v = d; else if (!v) v = notaDe(idx);
    }
    if (!v) continue;
    if (extras_fonte_percentual(i))
      snprintf(txt, sizeof txt, "%d%%", (v + 5) / 10);
    else
      snprintf(txt, sizeof txt, "%.1f", v / 10.0f);
    cartaoNota(x + col * (AVAL_CARD_W + AVAL_CARD_GAP), y,
               extras_caminho_marca(i), txt, a);
    col++;
  }
}

// "Mais como este" (More like this) tab: Trakt's /related. A column of titles
// with the year, and not the web's posters — Trakt's related returns an
// identifier and a name, and fetching a poster for twelve titles just to paint
// this tab would cost twelve network requests on every open. What the tab has
// to answer is "what else looks like this", and the name answers it.
// "Mais como este" in POSTERS, and not as a text list: that is how the web
// shows it (renderPreviewRail) and it is what the owner asked for on seeing
// the raw list. The poster comes from Trakt itself, with `extended=images` on
// /related — fetching art from another service would be one request per title
// just to paint this tab.
// "Mais como este" appears through TWO paths and they are not the same state:
//   SERIES -> it is a TAB, drawn in the SEC_ELENCO slot, with its own focus
//             (`relFoco`), because the cast row has a different count.
//   MOVIE  -> it is its own SECTION, SEC_RELACIONADOS, and `foco.coluna` rules.
//
// Only the first case was handled. In the movie the row RECEIVED focus (secaoN
// returns the right count) but nothing lit up and OK did not respond — it
// looked as if the whole section did not exist for the D-pad. This pair solves
// both at once.
static int relNaLista(void) {
  return foco.fileira == SEC_ELENCO || foco.fileira == SEC_RELACIONADOS;
}
static int relIndice(void) {
  return (foco.fileira == SEC_RELACIONADOS) ? foco.coluna : relFoco;
}

static void desenhaRelacionados(float x, float y, float a) {
  int n = extras_n_relacionados(), i;
  int naLista = relNaLista();
  int foc = relIndice();
  for (i = 0; i < n && i < 7; i++) {
    float cx = x + i * (REL_CARD_W + REL_CARD_GAP);
    GfxRect r = { cx, y, REL_CARD_W, REL_CARD_H };
    int aceso = naLista && i == foc;
    const char *po = extras_relacionado_poster(i);
    const char *ano = extras_relacionado_ano(i);
    GLuint t = po[0] ? tex_obter_larg(po, REL_CARD_W) : 0;
    float raio = raioCartaz(REL_CARD_W, REL_CARD_H);
    if (cx + REL_CARD_W > NV_TELA_W - NV_DETP_X) break;
    // The same glass/accent card as the studios wraps art and caption;
    // the poster stays intact on top, getting no tint or frame.
    if (aceso) {
      float ar, ag, ab;
      float alturaLegenda = 12.0f + 22.0f + (ano[0] ? 6.0f + 18.0f : 0.0f) + 8.0f;
      GfxRect cartao = { cx - 8.0f, y - 8.0f,
                         REL_CARD_W + 16.0f, REL_CARD_H + alturaLegenda + 16.0f };
      ajustes_acento(&ar, &ag, &ab);
      gfx_cartao_foco_vidro(cartao, 12.0f / cartao.h, 1.0f, a, ar, ag, ab);
    }
    { float aArte = revela_arte(&revRel[i], t != 0, SDL_GetTicks());
      if (t) {
        if (aArte < 0.999f) gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, a);
        gfx_tex_aspect_atual = tex_aspecto(po);
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, raio, 0, 0, 0, a * aArte);
        gfx_tex_aspect_atual = 0.0f;
      } else if (po[0] && !tex_falhou(po)) {
        gfx_esqueleto(r, raio, 0.133f, 0.133f, 0.133f, a);
      } else {
        gfx_cor(r, raio, 0.133f, 0.133f, 0.133f, a);
      } }
    { int c = aceso ? 255 : 225;
      TxtLinha lt = txt_linha_corta(TXT_COND_DET_META2, extras_relacionado_titulo(i),
                                    c, c, c, 255, REL_CARD_W);
      txt_desenhar_alpha(lt, cx, y + REL_CARD_H + 12.0f, a);
      if (ano[0]) {
        int cy = aceso ? 174 : 156;
        TxtLinha la = txt_linha(TXT_COND_MINI, ano, cy, cy + 2, cy + 9, 255);
        txt_desenhar_alpha(la, cx, y + REL_CARD_H + 12.0f + lt.h + 6.0f,
                           a * 0.95f);
      } }
  }
}

// Studio/network card: centered TMDB logo when there is one, the name when
// not — the web's `.detail-company-card` makes the same choice (img or span).
// The card is FOCUSABLE and OK opens the entity's browse (the same synthetic
// TMDB folder as the collections).
// THE NETWORK/STUDIO CARD. Three defects in one screenshot ("there's a messed
// up logo in network and studios"), and all three had the same root: the logo
// was drawn with GFX_CARD.
//
// 1. GFX_CARD IGNORES THE TEXTURE'S ALPHA — it reads only the RGB and clips by
//    the SDF. A brand logo is almost always cut out over transparency, so what
//    showed was the RGB of the transparent background (black, in most PNGs) as
//    if it were drawing. That was the "square" around the letters.
// 2. GFX_CARD does a 3% OVER-SCAN on each edge, a parallax reserve that only
//    makes sense on a poster. On a wordmark it eats the margin the file itself
//    reserves, and the art comes out with the ends cut off.
// 3. GFX_CARD DARKENS the art by 20% when `foco` is 0 (`cor *= 0.80`). A
//    brand logo has its own color; darkening it invents another.
//
// GFX_ARTE solves all three: full RGB and alpha, clipped by the same rounded
// mask, with no over-scan and no gain. The monochrome cut-out stays in
// GFX_MARCA; since the focused surface remains dark, the brand stays light
// while the card gets the configurable accent.
static void desenhaEstudio(float x, float y, int i, float f, float a) {
  GfxRect r = { x, y, EST_CARD_W, EST_CARD_H };
  const char *logo = extras_estudio_logo(i);
  float ar, ag, ab;
  GLuint t;
  if (f > 0.001f) {
    ajustes_acento(&ar, &ag, &ab);
    gfx_cartao_foco_vidro(r, 14.0f / EST_CARD_H, f, a, ar, ag, ab);
  } else {
    moldura(r, 14.0f, a);
  }
  t = logo[0] ? tex_obter(logo) : 0;
  if (t) {
    float ap = tex_aspecto(logo), w, h, fr, fg, fb;
    int recorte;
    if (ap <= 0.0f) ap = 3.0f;
    h = 52.0f; w = h * ap;
    if (w > EST_CARD_W - 36.0f) { w = EST_CARD_W - 36.0f; h = w / ap; }
    // CUT-OUT = the image's edge is transparent (tex_cor_fundo returns 2).
    // It is the same measure the guide uses to decide between tinting and
    // drawing, and it looks at the FILE, it does not guess from the name.
    recorte = tex_cor_fundo(logo, &fr, &fg, &fb) != 1;
    { GfxRect rl = { x + (EST_CARD_W - w) * 0.5f,
                     y + (EST_CARD_H - h) * 0.5f, w, h };
      gfx_tex_aspect_atual = 0.0f;
      if (recorte && tex_marca_escura(logo)) {
        float tom = 0.93f;
        gfx_rect(rl, t, GFX_MARCA, 0, 0, 0, 0.0f, tom, tom, tom, a);
      } else {
        gfx_rect(rl, t, GFX_ARTE, 0, 0, 0, 8.0f / h, 1, 1, 1, a);
      } }
  } else {
    int c = 208;
    TxtLinha ln = txt_linha_corta(TXT_COND_DET_META2, extras_estudio_nome(i),
                                  c, c, 220, 255,
                                  EST_CARD_W - 28.0f);
    txt_desenhar_alpha(ln, x + (EST_CARD_W - ln.w) * 0.5f,
                       y + (EST_CARD_H - ln.h) * 0.5f, a * 0.95f);
  }
}

// COLLECTION tab: the parts of the franchise, in the order TMDB returns them.
// Same vertical list as "Mais como este" — what changes is the source and the
// header with the collection's name.
static void desenhaColecao(float x, float y, float a) {
  int n = extras_n_colecao(), i;
  float y0 = y;
  if (extras_colecao_nome()[0]) {
    TxtLinha ln = txt_linha_corta(TXT_COND_DET_META2, extras_colecao_nome(),
                                  150, 154, 163, 255, 900.0f);
    txt_desenhar_alpha(ln, x, y0, a * 0.9f);
    y0 += ln.h + 16.0f;
  }
  for (i = 0; i < n && i < 7; i++) {
    float yl = y0 + i * 52.0f;
    int aceso = (foco.fileira == SEC_ELENCO) && i == relFoco;
    int c = aceso ? 255 : 225;
    if (aceso) {
      GfxRect faixa = { x - 16.0f, yl - 8.0f, 940.0f, 48.0f };
      gfx_cor(faixa, 10.0f / 48.0f, 1, 1, 1, 0.12f * a);
    }
    { TxtLinha lt = txt_linha_corta(TXT_COND_DET_META, extras_colecao_titulo(i),
                                    c, c, c, 255, 900.0f);
      txt_desenhar_alpha(lt, x, yl, a);
      { const char *ano = extras_colecao_ano(i);
        if (ano[0]) {
          TxtLinha la = txt_linha(TXT_COND_DET_META2, ano, 150, 154, 163, 255);
          txt_desenhar_alpha(la, x + lt.w + 18.0f, yl + 2.0f, a * 0.9f);
        } } }
  }
}

// "Comentarios" (Comments) tab: Trakt's /comments/likes, most liked first. One
// line with the user and the likes, and the wrapped text below.
// Comments in CARDS side by side, with the same frame as the rating cards, so
// they don't look like loose text in the middle of a screen made of components.
// Comment card IN THE REFERENCE'S FORMAT. MEASURED on the TCL: 722x466, gap of
// 25, corner ~20. What was here was 560x240 with the name and the likes on the
// SAME line — the card fit three lines of text and cut off the rest, and the
// commenter's rating did not show.
//
// The reference splits it into three blocks, and the order matters: NAME alone
// at the top, TEXT in the middle taking what is left, and a footer "10/10  17
// likes" stuck to the bottom. Read the name, decide whether it is of interest,
// and only then read — in that order.
// Section header, as in the reference: the trakt WORDMARK, "Comentários"
// beside it, "Avaliações do Trakt" below, and the "Série | Episódio" selector.
//
// None of this existed — the cards appeared loose, without saying where they
// came from or that there were two sets. The selector is not decoration:
// EPISODE comments are another query on Trakt, and without it half the content
// was unreachable.
#define COM_PILL_H    64.0f
#define COM_PILL_PAD  34.0f
// Header height, measured the same way cabecalhoComentarios walks it: 46 for
// the title + 44 for the subtitle + the pills (series only) + 28 of breathing
// room. It comes from a function and not a constant precisely because the
// movie one is smaller — hardcoding a single number would make one of the two
// wrong.
// BASE OF THE ACTIVE TAB on the series: the ABSOLUTE y where the content of
// the SEC_ELENCO slot ends.
//
// It exists because that slot draws things of VERY different heights depending
// on the tab: the cast is ~230, but "Mais como este" has a 318 poster plus the
// label. The Trakt section was always stacked from the height of the CAST, so
// on choosing "Recomendações" the posters went down over it. A single height
// can't be used: using the largest would push Trakt away from the cast for no
// reason, and using the smallest is the defect the owner saw.
static float baseDaAbaAtiva(void) {
  // The cast is drawn at NV_DETP_EL_Y itself; the other tabs at EL_Y + 40
  // (the `yAba` of desenhaSecao). They are two different starting points.
  switch (abaIdDe(abaInfo)) {
    // Details: the stacked sections start right under the tab bar.
    case ABA_DETALHES:
      return NV_DETP_EL_Y - NV_DETP_EL_GAP_TRAKT + 44.0f;
    case ABA_RELACIONADOS:
      return NV_DETP_EL_Y + 40.0f + REL_CARD_H + 12.0f
           + NV_DETP_EL_LINHA * 2.0f;          // titulo + ano sob o cartaz
    case ABA_AVALIACOES:
      if (ehSerie() && extras_n_temporadas() > 0)
        return NV_DETP_EL_Y + 40.0f + hmAltura();
      return NV_DETP_EL_Y + 40.0f + AVAL_CARD_H;
    case ABA_COLECAO: {
      int n = extras_n_colecao();
      if (n > 7) n = 7;
      return NV_DETP_EL_Y + 40.0f + 30.0f + (float)n * 52.0f;
    }
    default:
      return NV_DETP_EL_Y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY
           + NV_DETP_EL_PAPEL_DY + NV_DETP_EL_LINHA * 2.0f;
  }
}

static float alturaCabComentarios(void) {
  return 46.0f + 44.0f + (ehSerie() ? COM_PILL_H : 0.0f) + 28.0f;
}

// Selector labels, at file scope: the column count and the item width
// need them outside the drawing.
static const char *COM_ROT[2] = { "Série", "Episódio" };
// The episode pill SAYS which episode: "Episódio · T1E3". Without it the
// person has no way of knowing the cards follow the episode in focus on the
// row up there (the owner's request, #78). The text already comes out
// translated piece by piece because the assembled line is not in the language
// table.
static const char *rotuloPilulaCom(int k) {
  static char buf[64];
  int t = 0, ep = 0;
  if (k != 1) return COM_ROT[0];
  if (episodioDosComentarios(&t, &ep) && t > 0 && ep > 0) {
    char te[24];
    snprintf(te, sizeof te, i18n("T%dE%d"), t, ep);
    snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s", i18n(COM_ROT[1]), te);
    return buf;
  }
  return COM_ROT[1];
}

// The comments row has TWO natures in sequence: the selector pills (series
// only) and, after them, the CARDS.
//
// The cards had to become columns: they were drawn three and that was it,
// with no focus, so the other five that Trakt sends (EX_COMENT_MAX = 8) were
// unreachable — that was the "I couldn't navigate the comments".
static int nPilulasCom(void) { return ehSerie() ? 2 : 0; }
static int nCartoesCom(void) {
  int n = (ehSerie() && comentEp) ? extras_n_comentarios_ep()
                                 : extras_n_comentarios();
  return n > EX_COMENT_MAX ? EX_COMENT_MAX : n;
}

static float larguraPilulaCom(const char *rot) {
  TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, rot, 255, 255, 255, 255);
  return l.w + COM_PILL_PAD * 2;
}

// Draws the header and returns the Y where the CARDS start.
static float cabecalhoComentarios(float x, float y, float a) {
  float yy = y;
  // Wordmark. The brand is already in art/marcas/trakt.png, the same one the
  // ratings row uses — there is no "trakt" text drawn with a font, because the
  // logotype has its own design and writing the word would come out different
  // from the reference.
  //
  // GFX_CARD and not GFX_MARCA/GFX_TEXTO, for the same reason as the rating
  // card: the shape modes paint with the given color and discard the texture's
  // RGB, and the wordmark would become a silhouette. gfx_icone doesn't work
  // either — it builds the path from art/icones/, and the brand lives in
  // art/marcas/.
  //
  // art/marcas/trakt_wordmark.png (282x106, with alpha) — the real wordmark,
  // supplied by the owner. Before, I drew here the circular LOGOMARK
  // (trakt.png, 96x96) stretched to the width of a wordmark, and it came out
  // as a deformed red seal that was neither one thing nor the other.
  //
  // GFX_MARCA, and not GFX_CARD: card mode IGNORES THE TEXTURE'S ALPHA and
  // paints the whole rectangle, so a BOX came out behind the letters — with
  // the old file (screenshot, flat background) and with the vector one too,
  // because there the background is transparent and the RGB underneath is
  // black.
  //
  // GFX_MARCA exists exactly for this: the shape comes from the ALPHA and the
  // color comes from uCor. It works because the wordmark is ONE COLOR ONLY. It
  // would not work for the IMDb badge, which is yellow and black and needs the
  // file's RGB — and that is why the rating card stays on GFX_CARD.
  //
  // The height rules and the width comes from the file's REAL aspect —
  // hardcoding the width would deform the drawing if the art is replaced.
  float larguraMarca = 0.0f;
  { const char *cam = extras_caminho_marca_nome("trakt_wordmark");
    GLuint t = tex_obter_larg(cam, 160.0f);
    if (t) {
      float ap = tex_aspecto(cam);
      float h = 34.0f;
      if (ap <= 0.0f) ap = 282.0f / 106.0f;
      larguraMarca = h * ap;
      { GfxRect m = { x, yy + 6.0f, larguraMarca, h };
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect(m, t, GFX_MARCA, 0, 0, 0, 0.0f, 1, 1, 1, a); }
      larguraMarca += 14.0f;
    } }
  // Without the word "Comentários" beside the wordmark: the trakt logo already
  // says whose they are, and the subtitle right below already says what they
  // are. That was three labels for one thing.
  (void)larguraMarca;
  yy += 46.0f;
  { TxtLinha ls = txt_linha(TXT_COND_DET_META2, "Avaliações do Trakt", 179, 179, 179, 255);
    txt_desenhar_alpha(ls, x, yy, a * 0.95f); }
  yy += 44.0f;

  // The two pills. In a MOVIE only the series one exists — there is no
  // episode —, so the whole row disappears instead of showing a dead control.
  if (ehSerie()) {
    float px = x;
    int k;
    int fileira = SEC_COMENTARIOS;
    for (k = 0; k < 2; k++) {
      float w = larguraPilulaCom(rotuloPilulaCom(k));
      GfxRect r = { px, yy, w, COM_PILL_H };
      // MEASURED on the reference: the CHOSEN pill is WHITE with dark text, and the
      // other is #2D2D2D with white text. It is the opposite of the season
      // pills, where the chosen one stays dark and only the text turns white —
      // they are two components with their own rules, and I had applied the
      // wrong rule here.
      //
      // That is why FOCUS cannot be the inversion: the inversion is already
      // the "chosen" state. What remains is the white ring, which is the app's
      // other focus language and collides with nothing.
      float f = (nivel >= 1 && foco.fileira == fileira && foco.coluna == k)
                ? animFoco[fileira][k] : 0.0f;
      int sel = (comentEp == k);
      // FOCUS: white ring on the DARK pill, GROWTH on the white pill.
      //
      // A white ring around a white fill leaves a dark gap between the two,
      // and that gap is the "weird halo" — two whites separated by a black
      // line, which reads neither as focus nor as selection. On the already
      // inverted pill the focus is marked by SIZE, which is the same language
      // measured on the hero's circular buttons.
      //
      // REVISED on 16/09/2026 (NV_COR_FOCO rule, layout.h): FOCUS is the pill
      // filled in the highlight color with dark text, no ring. The CHOSEN pill
      // without focus is marked by the #6e6e6e border (3.9:1 over the
      // background) — "where you are" and "where the focus is" are
      // two things, and white is only the second. Before, the chosen one was
      // white and the focused one had a ring; with the focus also white there
      // would be two whites.
      // FIXED on 16/09/2026, the owner looking at the screenshot: "here it has
      // to be fill when selected and not the outline". The chosen-without-focus
      // was a #6e6e6e outline, and outline is precisely what the rule forbids.
      //
      // The THREE states became three FILLS of the same family, like the
      // Library's tab bar: full highlight on the focused one, highlight at 60%
      // on the chosen one at rest, #2D2D2D on the one that is neither. They are
      // three well-separated brightness steps, and none of them is a ring.
      { float cresce = 1.0f + 0.07f * f;
        float dw = r.w * (cresce - 1.0f), dh = r.h * (cresce - 1.0f);
        GfxRect rc = { r.x - dw * 0.5f, r.y - dh * 0.5f, r.w + dw, r.h + dh };
        float lum = 0.176f;                     // #2D2D2D
        gfx_cor(rc, NV_RAIO_PILL, lum, lum, lum, a);
        if (f > 0.01f) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                         gfx_cor(rc, NV_RAIO_PILL, ar, ag, ab, f * a); }
        else if (sel) { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
                        gfx_cor(rc, NV_RAIO_PILL, ar * 0.6f, ag * 0.6f,
                                ab * 0.6f, a); }
        r = rc; }
      // THE TEXT INK IS COMPUTED, not hardcoded: the highlight color is the
      // person's choice in Settings, and with a dark highlight black over its
      // 60% would be the same contrast defect in reverse. Rec.709 luminance of
      // the surface the text will land on, as a STEP in the middle of the
      // spring (f > 0.5) because an already rasterized line does not change
      // color.
      { float ar, ag, ab, ls; int cor;
        ajustes_acento(&ar, &ag, &ab);
        if (f > 0.5f)   ls = 0.2126f*ar + 0.7152f*ag + 0.0722f*ab;
        else if (sel)   ls = (0.2126f*ar + 0.7152f*ag + 0.0722f*ab) * 0.6f;
        else            ls = 0.176f;
        cor = (ls > 0.55f) ? 17 : 255;
        { TxtLinha l = txt_linha(TXT_COND_PLR_CORPO, rotuloPilulaCom(k), cor, cor, cor, 255);
          txt_peso(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a, 0.5f); } }
      px += w + COM_PILL_GAP;
    }
    yy += COM_PILL_H;
  }
  return yy + 28.0f;
}

static void desenhaComentarios(float x, float y, float a) {
  int daSerie = !(ehSerie() && comentEp);
  int n = daSerie ? extras_n_comentarios() : extras_n_comentarios_ep();
  int i;
  y = cabecalhoComentarios(x, y, a);
  // Loading and "there is none" are the SAME empty list; without separating the
  // two, the episode seemed never to have any comment at all.
  if (n == 0 && ajustes_estilo16() && !daSerie && extras_comentarios_ep_carregando()) {
    for (int k = 0; k < 3; k++)
      gfx_esqueleto((GfxRect){ x + k * (COM_CARD_W + 24.0f), y, COM_CARD_W, COM_CARD_H },
                    24.0f / COM_CARD_H, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                    NV_COR_ESQUELETO_B, a);
    return;
  }
  if (n == 0) {
    const char *msg = (!daSerie && extras_comentarios_ep_carregando())
                    ? "Carregando comentários…"
                    : "Nenhum comentário ainda.";
    TxtLinha l = txt_linha(TXT_COND_DET_META2, msg, 150, 154, 163, 255);
    txt_desenhar_alpha(l, x, y, a * 0.9f);
    return;
  }
  // ALL the cards, not three: the others Trakt sends were unreachable. What
  // limits what appears is the side clipping below, and what brings those
  // off-screen is the row's horizontal scroll.
  for (i = 0; i < n; i++) {
    float cx = x + i * (COM_CARD_W + COM_CARD_GAP) - scrollSec[SEC_COMENTARIOS];
    GfxRect card = { cx, y, COM_CARD_W, COM_CARD_H };
    int foc = (nivel >= 1 && foco.fileira == SEC_COMENTARIOS &&
               foco.coluna - nPilulasCom() == i);
    float px, larg;
    // Off screen on both sides: don't even draw. There are up to 8 cards of 722
    // px, and painting those nobody sees costs fill rate on a device where it
    // is the scarce resource.
    if (cx > NV_TELA_W || cx + COM_CARD_W < 0.0f) continue;
    char rodape[64];
    px = cx + COM_PAD; larg = COM_CARD_W - COM_PAD * 2;
    // FILLED FOCUS, NOT OUTLINED. It was a ring in the highlight color around
    // the card; the owner had the outline removed here too. The focused card
    // becomes the light surface #F5F5F5 and the three lines of text invert —
    // same language as the rest of the app (font sheet, side panel, Agenda).
    //
    // The swap is a STEP and not interpolated: `txt_linha` keeps the line
    // already rasterized in the requested color, so a color varying per frame
    // would be a new cache entry per frame.
    moldura(card, 20.0f, a);
    int tintaEsc = 1;   // tinta escura sobre o foco (realce claro); 0 = clara
    if (foc) { float fr, fg, fb; tintaEsc = ajustes_acento_tinta(&fr, &fg, &fb) < 0.5f;
      gfx_cor(card, 20.0f / (COM_CARD_W < COM_CARD_H ? COM_CARD_W
                                                     : COM_CARD_H),
              fr, fg, fb, a); }

    { TxtLinha lu = txt_linha_corta(TXT_COND_ROW_TITULO,
                                    daSerie ? extras_comentario_usuario(i)
                                            : extras_comentario_ep_usuario(i),
                                    foc ? (tintaEsc ? 17 : 255) : 238, foc ? (tintaEsc ? 17 : 255) : 241,
                                    foc ? (tintaEsc ? 20 : 255) : 248, 255, larg);
      txt_desenhar_alpha(lu, px, y + COM_PAD, a); }

    // The text stops BEFORE the footer: without the line cap it went over the
    // likes. 6 lines of 30 end at 246; the footer starts at 288.
    txt_bloco(TXT_COND_DET_META2, daSerie ? extras_comentario_texto(i)
                                     : extras_comentario_ep_texto(i),
              foc ? (tintaEsc ? 45 : 235) : 190, foc ? (tintaEsc ? 47 : 236) : 195, foc ? (tintaEsc ? 52 : 240) : 205,
              px, y + COM_PAD + 42.0f, larg, 30.0f, a * 0.95f, 6);

    { int nota = daSerie ? extras_comentario_nota(i)
                         : extras_comentario_ep_nota(i);
      int cur  = daSerie ? extras_comentario_curtidas(i)
                         : extras_comentario_ep_curtidas(i);
      if (nota > 0)
        snprintf(rodape, sizeof rodape, i18n("%d/10   %d curtidas"), nota, cur);
      else
        snprintf(rodape, sizeof rodape, i18n("%d curtidas"), cur);
      { TxtLinha lr = txt_linha(TXT_COND_CAPTION2, rodape,
                                foc ? (tintaEsc ? 88 : 215) : 132, foc ? (tintaEsc ? 90 : 216) : 138,
                                foc ? (tintaEsc ? 96 : 222) : 150, 255);
        txt_desenhar_alpha(lr, px, y + COM_CARD_H - COM_PAD - lr.h, a * 0.9f); } }
  }
}

// --- THE TWO ON-DEMAND SECTIONS ---------------------------------------------
//
// THE TEASER: what the section shows before anyone enters it. Three lines in
// the SAME typography and the SAME gaps that the header of the two modules uses
// (TXT_HEADLINE, then TXT_DET_META2), so the title doesn't jump when the real
// panel is born on top of it — only the body appears below.
//
// The third line states the COST. It is not a technical excuse leaked onto the
// screen: it is the answer to the question the drawing raises by itself ("why
// is this empty if everything else has already loaded?"). The same one the
// comments section answers with the "Série | Episódio" selector, which also
// only fetches when chosen.
static float desenhaChamada(float x, float y, const char *titulo,
                            const char *fonte, const char *custo, float a) {
  TxtLinha lt = txt_linha(TXT_COND_HEADLINE, i18n(titulo), 255, 255, 255, 255);
  TxtLinha lf = txt_linha_corta(TXT_COND_DET_META2, i18n(fonte), 150, 153, 162, 255,
                                NV_TELA_W - NV_DETP_X * 2);
  TxtLinha lc = txt_linha_corta(TXT_COND_DET_META2, i18n(custo), 108, 111, 120, 255,
                                NV_TELA_W - NV_DETP_X * 2);
  txt_desenhar_alpha(lt, x, y, a);
  txt_desenhar_alpha(lf, x, y + lt.h + 6.0f, a * 0.95f);
  txt_desenhar_alpha(lc, x, y + lt.h + 6.0f + lf.h + 10.0f, a * 0.9f);
  return lt.h + 6.0f + lf.h + 10.0f + lc.h;
}

// THE THREE CHARTS, stacked. Each returns what it occupied — the only way to
// know the height, because it depends on the text that fit and on how many
// episodes answered.
//
// The page's `a` is not passed on: the modules draw with txt_desenhar and
// gfx_cor with their own alpha, with no opacity parameter. It is not a problem
// here because these sections sit ~1900 px from the top of the document and
// only show with the page already settled (pg == 1); opening the screen never
// shows them.
static float desenhaAudiencia(int banda, float x, float y, float a) {
  GfxRect r = { x, y, NV_TELA_W - NV_DETP_X * 2, 0.0f };
  // The TEASER stays only in the FIRST band: the other two don't even exist
  // before someone enters (secaoN returns 0), so repeating the notice three
  // times would be three times the same paragraph about the same thing.
  if (!audAberta)
    return desenhaChamada(x, y, "Audiência da temporada",
                          "Quem marcou cada episódio no Trakt — não é a audiência geral",
                          "Uma consulta por episódio: carrega quando você desce até aqui",
                          a);
  if (banda == 0) return serieaud_arco(r);
  if (banda == 1) return serieaud_radar(r);
  return serieaud_digital(r);
}

// QUOTES ON THE LEFT, FACT SHEET ON THE RIGHT. They are two different sources
// (Wikiquote and Wikidata) with VERY different coverage — 11 of 14 movies have
// quotes, 2 of 12 series; the Wikidata sheet almost always has some field —,
// and that is why they sit side by side and not one under the other: the right
// column is what keeps the section from being a whole screen with a single
// "there is none" line in the middle.
static float desenhaFrases(float x, float y, float a) {
  GfxRect q = { x, y, FR_COL_W, 0.0f };
  GfxRect f = { x + FR_COL_W + FR_COL_GAP, y,
                NV_TELA_W - NV_DETP_X * 2 - FR_COL_W - FR_COL_GAP, 0.0f };
  float hq, hf;
  if (!frasesAberta)
    return desenhaChamada(x, y, "Frases e ficha de produção",
                          "Wikiquote e Wikidata — nada escrito por nós",
                          "Duas consultas: carrega quando você desce até aqui",
                          a);
  hq = seriefrases_desenhar(q);
  hf = seriefrases_desenhar_fatos(f);
  return hq > hf ? hq : hf;
}

// POINTER (#99). r < 0 = hero button `c` (level 0); otherwise section r,
// column c (level 1) — the same variables the arrows change in detail_evento.
static void ponteiroDetalhe(int r, int c) {
  if (r < 0) {
    if (c < 0 || c >= nBotoes()) return;
    nivel = 0; botao = c;
    return;
  }
  if (r >= N_SECOES || c < 0 || c >= secaoColunas(r)) return;
  nivel = 1;
  foco.fileira = r; foco.coluna = c; foco.colunaLembrada[r] = c;
}
// Height of the clickable area of a section item; 0 = a section the pointer
// does not focus per item (single drawing, internal list with its own focus).
static float alturaAlvo(int r) {
  switch (r) {
    case SEC_TEMPORADAS: return NV_DETP_TEMP_H;
    case SEC_EPISODIOS:  return epH();
    case SEC_ABAS_INFO:  return NV_DETP_ABA_H;
    case SEC_TRAILERS:   return NV_DETF_TR_VIDEO_H;
    case SEC_ESTUDIOS:   return EST_CARD_H;
    case SEC_ELENCO:     return NV_DETP_EL_AVATAR + 90.0f;
    default:             return 0.0f;
  }
}

static void desenhaSecao(int r, float a, Uint32 agora) {
  int n = secaoN(r);
  // 1.6: WHICH ROW HAS THE FOCUS must read from across the room (Roro: the
  // cast row and the tab row looked alike). Rows other than the focused one
  // step back to 55%, on a spring; nothing dims while the hero has focus.
  if (ajustes_estilo16() && r < 16) {
    float k = linhaFocoA[r] < 0.0f ? 0.0f : linhaFocoA[r] > 1.0f ? 1.0f : linhaFocoA[r];
    a *= 0.55f + 0.45f * k;
  }
  // Info tab other than "Criador e elenco": the web SWAPS the section's
  // content (per-episode ratings, row of similar titles, trailer). None of
  // that data exists in the native catalog, and the web shows exactly this
  // line when the data is missing (`.series-insight-empty`).
  //
  // Swap, and not overlay: on the first capture from the device the message
  // came out ON TOP of the cast avatars, and both became illegible.
  if (ehSerie()) { int aba = abaIdDe(abaInfo);
    float yAba = NV_DETP_EL_Y - scrollY + 40.0f;
    if (r == SEC_ELENCO && aba == ABA_AVALIACOES) {
      // A series with per-episode ratings shows the web's panel; the rest (movie, or
      // a series without that source) falls back to the rating cards.
      if (ehSerie() && extras_n_temporadas() > 0)
        desenhaNotasEpisodio(NV_DETP_X, yAba, a);
      else
        desenhaAvaliacoes(NV_DETP_X, yAba, a);
      return;
    }
    if (r == SEC_ELENCO && aba == ABA_RELACIONADOS) {
      desenhaRelacionados(NV_DETP_X, yAba, a); return;
    }
    if (r == SEC_ELENCO && aba == ABA_COLECAO) {
      desenhaColecao(NV_DETP_X, yAba, a); return;
    }
    if (r == SEC_ELENCO && aba == ABA_COMENTARIOS) {
      desenhaComentarios(NV_DETP_X, yAba, a); return;
    } }
  if (n <= 0) return;
  // MOVIE reads the stacked layout; SERIES keeps the measured coordinates. Note
  // that on the series the GROUP's top and the DRAWING y are different numbers
  // (the seasons group starts at 1080 and the pill is drawn at 1160), which is
  // why the two constants coexist instead of one coming from the other.
  float y;
  if (!ehSerie()) y = conteudoSec[r];
  else switch (r) {
    case SEC_TEMPORADAS: y = NV_DETP_TEMP_Y; break;
    case SEC_EPISODIOS:  y = NV_DETP_EP_Y;   break;
    case SEC_ABAS_INFO:  y = NV_DETP_ABA_Y;  break;
    // THE TRAKT SECTION IS STACKED, not measured: it comes AFTER the cast and the
    // cast's height varies (a long name wraps onto two lines). The `default`
    // below sent it to NV_DETP_EL_Y, which is the y of the CAST itself — that is
    // why it was drawn over the avatars.
    //
    // Fixing recalcularLayout was not enough: that governs focus and scroll,
    // and this switch is what chooses where to DRAW. They were two numbers for
    // the same place, and only one of them had been fixed.
    // Studios is stacked like the comments: it comes AFTER the tab's row, and
    // the `default` would send it to the cast's y — over the avatars.
    case SEC_AUD_ARCO:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_TRAILERS:
    case SEC_FRASES:
    case SEC_COMENTARIOS:
    case SEC_ESTUDIOS:    y = conteudoSec[r]; break;
    default:             y = NV_DETP_EL_Y;   break;
  }
  y -= scrollY;

  // SECTION TITLE ("Temporadas", "Elenco"), like the reference. The port had
  // no header at all and the rows appeared loose, without saying what they
  // were. It sits ABOVE the row and disappears along with it on scroll.
  // Only "Temporadas". The cast row is already labeled by the TAB above it
  // ("Criador e elenco"), and an "Elenco" header right below it said the same
  // thing twice — on the first attempt the two even overlapped.
  // On the SERIES only "Temporadas": the cast row is already labeled by the
  // "Criador e elenco" tab right above, and an "Elenco" header below it said
  // the same thing twice. On the MOVIE there are no tabs, so each section
  // carries its own name — which is what makes the page legible without the bar.
  //
  // On the SERIES there is NO header AT ALL. There used to be "Temporadas"
  // above the row of pills; the reference on the device doesn't have it: the
  // "Temporada 1" pill already says what the row is, and the label above it
  // repeated the word twice on consecutive lines. On the MOVIE each section
  // still carries its own name, because there is no tab bar there to say what
  // is what.
  { const char *cab = cabecalhoDe(r);   // on the series, only "Trailers"
    if (cab) {
      TxtLinha lc = txt_linha(TXT_COND_HEADLINE, cab, 245, 248, 255, 255);
      txt_desenhar_alpha(lc, NV_DETP_X, y - lc.h - NV_DETF_CAB_GAP, a);
    } }
  { float alt = alturaSecao(r);
    if (y > NV_TELA_H || y + alt < -40.0f) return; }

  // The summary of the CHOSEN season, above the pills. After the culling (it
  // draws above `y`, within the same strip) and before the column loop,
  // because it belongs to no pill: it is one line per ROW. On a movie
  // secaoN(SEC_TEMPORADAS) already returned 0 and we never get here.
  if (r == SEC_TEMPORADAS) resumoTemporada(NV_DETP_X, y, a);

  // On the series the studios/networks section has no external header — the
  // title comes out here, like the "trakt Comentarios" comes out inside the
  // comments section.
  if (r == SEC_ESTUDIOS && ehSerie()) {
    TxtLinha lt = txt_linha(TXT_COND_DET_META2, "Redes e estúdios", 150, 154, 163, 255);
    txt_desenhar_alpha(lt, NV_DETP_X, y, a * 0.9f);
  }

  for (int c = 0; c < n && c < N_ITENS; c++) {
    float f = animFoco[r][c];
    float x = xItem(r, c) - scrollSec[r];
    float w = larguraItem(r, c);
    if (x > NV_TELA_W || x + w < -w) continue;
    if (ponteiro_ativo() && a > 0.3f && c < secaoColunas(r) && alturaAlvo(r) > 0.0f)
      ponteiro_alvo(x, r == SEC_ESTUDIOS && ehSerie() ? y + EST_TITULO_H : y,
                    w, alturaAlvo(r), ponteiroDetalhe, NULL, r, c);
    switch (r) {
      case SEC_TEMPORADAS: {
        GfxRect b = { x, y, w, NV_DETP_TEMP_H };
        desenhaTemporada(b, c, f, a);
        if (foco.fileira == r && foco.coluna == c) desenhaHold(b, a);
        break;
      }
      case SEC_EPISODIOS: {
        GfxRect b = { x, y, epW(), epH() };
        desenhaEpisodio(b, c, f, a, agora);
        if (foco.fileira == r && foco.coluna == c) {
          GfxRect th = { x, y, epW(), epThumbH() };
          desenhaHold(th, a);
        }
        break;
      }
      case SEC_ABAS_INFO: {
        desenhaAbaInfo(x, y, c, f, a);
        if (c + 1 < n && !ajustes_estilo16()) {
          TxtLinha d = txt_linha(TXT_COND_PLR_CORPO, "|", 128, 128, 128, 255);
          txt_peso(d, x + w + NV_DETP_ABA_SEP,
                   y + (NV_DETP_ABA_H - d.h) * 0.5f, a, 1.4f);
        }
        break;
      }
      case SEC_TRAILERS: desenhaTrailer(x, y, c, f, a); break;
      // They reuse the drawing that already served the series TABS: it is the same
      // content, only now in a section of its own instead of behind a tab.
      case SEC_RELACIONADOS:
        if (c == 0) {
          if (relacionadosCarregando()) desenhaEsqueletoRelacionados(y, a);
          else                          desenhaRelacionados(NV_DETP_X, y, a);
        }
        break;
      case SEC_COMENTARIOS:  desenhaComentarios(NV_DETP_X, y, a); break;
      // ONCE ONLY, and not once per column: the columns of these two are positions
      // inside a single drawing (the featured episode, the featured quote),
      // like the "Mais como este" posters on the movie. The measured height goes
      // back to the next frame's stacking.
      case SEC_AUD_ARCO:
      case SEC_AUD_RADAR:
      case SEC_AUD_DIGITAL:
        if (c == 0)
          audAlt[r - SEC_AUD_ARCO] =
              desenhaAudiencia(r - SEC_AUD_ARCO, NV_DETP_X, y, a);
        break;
      case SEC_FRASES:
        if (c == 0) frasesAlt = desenhaFrases(NV_DETP_X, y, a);
        break;
      case SEC_ESTUDIOS:
        desenhaEstudio(x, y + (ehSerie() ? EST_TITULO_H : 0.0f), c, f, a);
        break;
      case SEC_DETALHES: desenhaDetalhes(x, y, f, a); break;
      default: desenhaElenco(x, y, c, f, a); break;
    }
  }

}

// The page's structure shows while Cinemeta answers. It does not enter
// secaoN(): a skeleton gets no focus and invents no items. It takes exactly
// the final coordinates of the seasons/episodes, so the answer only fills in
// the blocks and doesn't shift the page under the remote control.
static void desenhaEsqueletoEpisodios(float a) {
  int c;
  float yt, ye;
  if (!ehSerie() || cat_n_episodios(idx) > 0 ||
      !desc_episodios_carregando(idx)) return;
  yt = NV_DETP_TEMP_Y - scrollY;
  ye = NV_DETP_EP_Y - scrollY;

  if (yt < NV_TELA_H && yt + NV_DETP_TEMP_H > 0) {
    for (c = 0; c < 3; c++) {
      float w = c == 0 ? 238.0f : 214.0f;
      GfxRect p = { NV_DETP_X + c * 276.0f, yt, w, NV_DETP_TEMP_H };
      gfx_cor(p, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    }
  }
  if (ye < NV_TELA_H && ye + epH() > 0 && !epLimpo()) {
    for (c = 0; c < 3; c++) {
      float x = NV_DETP_X + c * NV_DETP_EP_PASSO;
      GfxRect card = { x, ye, NV_DETP_EP_W, NV_DETP_EP_H };
      GfxRect selo = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_SELO_Y,
                       108.0f, NV_DETP_EP_SELO_H };
      GfxRect titulo = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_TIT_Y,
                         292.0f, 25.0f };
      GfxRect sin1 = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_SIN_Y,
                       NV_DETP_EP_TEXTO_W, 18.0f };
      GfxRect sin2 = { sin1.x, sin1.y + NV_DETP_EP_LD_SIN, 420.0f, 18.0f };
      gfx_cor(card, NV_DETP_EP_RAIO / NV_DETP_EP_H,
              0.105f, 0.11f, 0.12f, a * 0.82f);
      gfx_cor(selo, 0.48f, 0.19f, 0.20f, 0.22f, a * 0.70f);
      gfx_cor(titulo, 0.5f, 0.25f, 0.26f, 0.28f, a * 0.62f);
      gfx_cor(sin1, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_cor(sin2, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
    }
  }
}

// The movie's RECOMMENDATIONS: five posters and the title line, at the final
// coordinates. Same rule as the episodes skeleton — it takes exactly the place
// the content will take, so the arrival of the answer only fills in.
static void desenhaEsqueletoRelacionados(float y, float a) {
  int c;
  if (y > NV_TELA_H || y + REL_CARD_H < -40.0f) return;
  for (c = 0; c < 5; c++) {
    float x = NV_DETP_X + c * (REL_CARD_W + REL_CARD_GAP);
    GfxRect card = { x, y, REL_CARD_W, REL_CARD_H };
    GfxRect tit  = { x, y + REL_CARD_H + 12.0f, REL_CARD_W * 0.82f, 20.0f };
    GfxRect ano  = { x, y + REL_CARD_H + 40.0f, 62.0f, 15.0f };
    if (x + REL_CARD_W > NV_TELA_W - NV_DETP_X) break;
    gfx_cor(card, raioCartaz(REL_CARD_W, REL_CARD_H), 0.133f, 0.133f, 0.133f, a * 0.82f);
    gfx_cor(tit, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_cor(ano, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// Same idea for the movie's CAST: six avatars and the two text lines at
// the final coordinates, with the "Elenco" header in its place.
static void desenhaEsqueletoElenco(float a) {
  if (!elencoCarregando()) return;
  float y = conteudoSec[SEC_ELENCO] - scrollY;
  if (y > NV_TELA_H || y + NV_DETF_EL_ALT < -40.0f) return;
  { TxtLinha lc = txt_linha(TXT_COND_HEADLINE, "Elenco", 245, 248, 255, 255);
    txt_desenhar_alpha(lc, NV_DETP_X, y - lc.h - NV_DETF_CAB_GAP, a); }
  for (int c = 0; c < 6; c++) {
    float x = NV_DETP_X + c * NV_DETP_EL_PASSO;
    GfxRect av = { x, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
    GfxRect nome = { x, y + NV_DETP_EL_AVATAR + NV_DETP_EL_NOME_DY + 4.0f,
                     c % 2 ? 150.0f : 184.0f, 20.0f };
    GfxRect papel = { x, nome.y + NV_DETP_EL_PAPEL_DY, 110.0f, 16.0f };
    gfx_cor(av, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    gfx_cor(nome, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_cor(papel, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// PERSON SHEET — the screen the web calls castDetailScreen. It takes the whole
// screen over an opaque background, with the photo and bio on the left and the
// filmography in poster cards on the right. There is no measured web layout to
// copy here (the web screen is a scrollable page of fluid width), so the
// measurements follow those this screen already uses: gutter of 96, poster of
// 212x318, card with the same radius as the others.

static void desenhaPessoa(float a) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a);

  { GLuint t = pessoa_foto()[0] ? tex_obter(pessoa_foto()) : 0;
    GfxRect r = { NV_DETP_X, 96.0f, PES_FOTO_W, PES_FOTO_H };
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(pessoa_foto());
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, raioCartaz(PES_FOTO_W, PES_FOTO_H), 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(r, raioCartaz(PES_FOTO_W, PES_FOTO_H), 0.13f, 0.13f, 0.13f, a);
    } }

  { float y = 96.0f + PES_FOTO_H + 32.0f;
    TxtLinha ln = txt_linha_corta(TXT_COND_TITULO3, pessoa_nome(), 245, 248, 255, 255,
                                  PES_FOTO_W);
    txt_desenhar_alpha(ln, NV_DETP_X, y, a);
    y += ln.h + 10.0f;
    if (pessoa_area()[0]) {
      TxtLinha la = txt_linha(TXT_COND_DET_META2, pessoa_area(), 150, 154, 163, 255);
      txt_desenhar_alpha(la, NV_DETP_X, y, a * 0.9f);
      y += la.h + 18.0f;
    }
    if (pessoa_bio()[0])
      txt_bloco(TXT_COND_DET_META2, pessoa_bio(), 190, 195, 205, NV_DETP_X, y,
                PES_FOTO_W, 32.0f, a * 0.9f, 6);
  }

  { int n = pessoa_n_creditos(), i;
    float x0 = PES_COL_X;
    TxtLinha lt = txt_linha(TXT_COND_HEADLINE, "Filmografia", 245, 248, 255, 255);
    txt_desenhar_alpha(lt, x0, 96.0f, a);
    // An empty grid said nothing (Roro saw a blank page, 2026-12-08): say
    // whether it is still loading, failed, or the person has no titles.
    if (n == 0) {
      int st = pessoa_estado();
      TxtLinha lm = txt_linha(TXT_COND_DET_META2,
                              st == 0 ? "Carregando filmografia…"
                              : st < 0 ? "Não foi possível carregar a filmografia."
                                       : "Nenhum título encontrado.",
                              150, 154, 163, 255);
      txt_desenhar_alpha(lm, x0, 96.0f + lt.h + 28.0f, a);
    }
    for (i = 0; i < n; i++) {
      int col = i % PES_POR_LINHA, lin = i / PES_POR_LINHA;
      float x = x0 + col * (PES_CARD_W + PES_CARD_GAP);
      float y = 96.0f + lt.h + 28.0f + (lin - pessoaLinha) * (PES_CARD_H + 92.0f);
      if (lin < pessoaLinha) continue;
      GfxRect r = { x, y, PES_CARD_W, PES_CARD_H };
      const char *po = pessoa_credito_poster(i);
      GLuint t = po[0] ? tex_obter_larg(po, PES_CARD_W) : 0;
      if (y + PES_CARD_H > NV_TELA_H - 24.0f) break;
      if (i == pessoaFoco) {
        GfxRect anel = { r.x - 4, r.y - 4, r.w + 8, r.h + 8 };
        gfx_cor(anel, raioCartaz(PES_CARD_W, PES_CARD_H), 1, 1, 1, a);
      }
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(po);
        gfx_rect(r, t, GFX_CARD, i == pessoaFoco ? 1.0f : 0.0f, 0, 0,
                 raioCartaz(PES_CARD_W, PES_CARD_H), 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        gfx_cor(r, raioCartaz(PES_CARD_W, PES_CARD_H), 0.13f, 0.13f, 0.13f, a);
      }
      { TxtLinha lc = txt_linha_corta(TXT_COND_DET_META2, pessoa_credito_titulo(i),
                                      230, 234, 242, 255, PES_CARD_W);
        txt_desenhar_alpha(lc, x, y + PES_CARD_H + 12.0f, a);
        { const char *ano = pessoa_credito_ano(i);
          const char *pap = pessoa_credito_papel(i);
          char sub[96];
          snprintf(sub, sizeof sub, "%s%s%s", ano,
                   (ano[0] && pap[0]) ? "  \xc2\xb7  " : "", pap);
          if (sub[0]) {
            TxtLinha ls = txt_linha_corta(TXT_COND_MINI, sub, 140, 144, 153, 255,
                                          PES_CARD_W);
            txt_desenhar_alpha(ls, x, y + PES_CARD_H + 12.0f + lc.h + 6.0f,
                               a * 0.9f);
          } } }
    } }
}


static void desenharDetalhe(Uint32 agora) {
  if (!aberto) return;
  // LIVE COLOR: the title page rules the color, above the home that may be
  // drawn underneath (the priority resolves the same frame). The key is the
  // SAME art the background asks for at full screen right below.
  { const char *cv = arteDe(idx), *lg = logoDe(idx);
    if (cv) corviva_definir(cv, CORVIVA_DETALHE);
    if (lg) corviva_definir_logo(lg, CORVIVA_DETALHE); }
  float s = suave(t), a2 = fase2();

  if (!detail_cobre_tela()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, s);   // #0d0d0d, the web's background
    // Immersive: the SAME light that main.c paints after the clear, rising along
    // with the background. Without it, on the frame where the detail starts to
    // cover the screen (the home stops being drawn) the light underneath
    // appeared all at once.
    gfx_ambiente(s);
  }
  gfx_sem_recorte();

  // --- full-bleed backdrop --------------------------------------------------
  // The detail screen is a 1920x1080 image at (0,0) with the vignette on top;
  // there is no card, no frame, no neighboring titles.
  //
  // THE BACKDROP DOES NOT GROW FROM THE CARD. It was the last remnant of the
  // Apple app's flight: the rectangle came out of item.rect and opened up to
  // the screen. The owner described the right behavior — "only the posters go
  // down and keep the background, and the background is the art of the selected
  // movie" — and flying the rectangle is the opposite of that: the art comes in
  // small and grows, instead of already being there.
  //
  // Now the art takes the screen from the first frame and only gains opacity.
  // What moves are the home's rows, which go down (see home_desenhar, which
  // reads detail_progresso).
  // THE BACKGROUND DOES NOT SWAP: it CONTINUES. The home hero already showed
  // this same title's art, so the detail backdrop is born in the exact rect it
  // was in and grows from there to full screen, without flicker and without
  // crossfade — with the full-screen hero the two rects are practically the
  // same and the eye sees no movement at all, only the text rearranging.
  // Before, the art came in from zero gaining opacity over the identical art
  // that was already there, which gave a flash in the middle of the transition.
  GfxRect alvo; float aEntrada;
  // FULL-SCREEN TRAILER: the whole screen is a hole, nothing from the page on top.
  if (trailer_cheia()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    // SOUND SWAP (twin playlist reload): the plane is empty for a moment, so
    // the backdrop covers it and then fades off the video as it comes back,
    // instead of a black screen (Roro, 07/12).
    static Uint32 trocaFim;
    static int trocava;
    float aArte = 0.0f;
    Uint32 agoraT = SDL_GetTicks();
    if (trailer_trocando()) { aArte = 1.0f; trocava = 1; trocaFim = 0; }
    else if (trocava) {
      if (!trocaFim) trocaFim = agoraT;
      aArte = 1.0f - (float)(agoraT - trocaFim) / 280.0f;
      if (aArte <= 0.0f) { aArte = 0.0f; trocava = 0; }
    }
    gfx_furo(tela);
    if (aArte > 0.0f) {
      const char *arteT = arteDe(idx);
      GLuint texT = arteT ? tex_obter_hero(arteT) : 0;
      if (texT) gfx_rect(tela, texT, GFX_DETALHE, 0.0f, 0, 0, 0.0f, 0, 0, 0, aArte);
      else gfx_cor(tela, 0.0f, 0.05f, 0.05f, 0.055f, aArte);
    }
    return;
  }
  backdropRect(&alvo, &aEntrada);
  const char *arte = arteDe(idx);
  int artePoster = arteDetalheEhPoster(idx);
  // Full-screen backdrop: asks for the 1920 cap. With the common cap of 960 the
  // art was decoded at half resolution and enlarged to double on the screen.
  GLuint tex = arte ? tex_obter_hero(arte) : 0;
  // On scroll, the web does NOT blur the art: it ERASES it. Measured in
  // `.series-detail-shell.detail-scrolled` — the backdrop goes to `opacity: 0.15`
  // and the vignette to 0, both in 0.8s cubic-bezier(.4,0,.2,1).
  //
  // THE VEIL IS FULL SCREEN and was expensive on a GPU already drowning in fill
  // (measured: clr=38.3ms with the CPU idle). But it paints #0d0d0d — which is
  // EXACTLY the color main.c clears the frame with (NV_COR_FUNDO_*). With the
  // screen already covered by the detail, there is no home or other screen
  // underneath: there is the glClear. Painting #0d0d0d over #0d0d0d doesn't
  // change a pixel, and the whole layer goes away.
  //
  // It stays when the screen is NOT covered: there the home is underneath, and
  // the veil is what erases it.
  if (pg > 0.01f && !detail_cobre_tela()) {
    GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, pg);
  }
  // 4th parameter = strength of the VIGNETTE, not "focus". It goes to 0 along
  // with the scroll, which is the missing pair: the web erases the art to 15%
  // AND removes the vignette at the same time. The fallback poster uses a
  // contained composition, with no cover crop.
  desenhaArteDetalhe(alvo, tex, arte, artePoster,
                     tex ? aEntrada * (1.0f - 0.85f * pg) : 1.0f, pg);


  // The hero SCROLLS with the document: it neither disappears nor is replaced by
  // a fixed header. That was what made the port's page look like another screen
  // instead of the same screen scrolled.
  // The content RISES into place while appearing, instead of just popping in:
  // it is the counterpart of the home's text, which goes down and fades. Together
  // it reads as one block changing arrangement, which is what the owner asked
  // for.
  { float c = anim_suave(trailerCopy);
    // Cinema mode: the block goes down 220 px while fading; the small logo enters
    // in the bottom corner. The two springs are the same, so the crossing is
    // clean. With "Trocar arte" (Change art) open, the page text leaves and the
    // art stays: what is being chosen is the background, and it needs the screen
    // (the screen draws the logo).
    float ta = trocaarte_visivel();
    heroWeb(a2 * (1.0f - c) * (1.0f - ta), -scrollY + (1.0f - a2) * NV_TELA_H * 0.05f + c * 220.0f);
    if (c > 0.005f) logoCinema(c * a2);
    if (ta > 0.005f) trocaarte_desenhar(logoDe(idx)); }


  if (pg <= 0.01f && scrollY < 1.0f) {
    if (pessoaAberta) { ponteiro_camada(); desenhaPessoa(s); }
    if (episodios_menu_aberto()) ponteiro_camada();
    return;
  }
  desenhaEsqueletoEpisodios(pg);
  desenhaEsqueletoElenco(pg);
  for (int r = 0; r < N_SECOES; r++) desenhaSecao(r, pg, agora);
  // ON TOP of everything: the sheet is another screen, not a section of this one.
  // The pointer (#99) reaches the page underneath neither of the two.
  if (pessoaAberta) { ponteiro_camada(); desenhaPessoa(s); }
  // And the watched menu on top of the sheet too: it is the last to open.
  if (episodios_menu_aberto()) ponteiro_camada();
  episodios_menu_desenhar();
}

int detail_indice(void) { return idx; }
// AGE-RATING LIMIT (restricao.c): a play request for a title above the active
// profile's limit is swallowed here and a banner explains why. Same rating the
// sheet shows: TMDB's for the viewer's country, else the catalog's.
static Uint32 bloqueioAte;
static int bloqueado(void) {
  const CatItem *ci = cat_item(idx);
  const char *v = extras_ficha_classificacao();
  if (!v || !v[0]) v = (ci && ci->classificacao[0]) ? ci->classificacao : NULL;
  if (!restricao_bloqueia(v)) return 0;
  bloqueioAte = SDL_GetTicks() + 3500;
  return 1;
}
static int liberar(int pedido) { return pedido && !bloqueado(); }

// A TRAILER THE PERSON ASKED FOR (button or Extras card) plays full screen WITH
// SOUND (Roro, 06/12: "it should play the trailer with sound by default").
// DOWN still mutes. Autoplay and poster trailers stay muted. When the muted
// background trailer is already on, it grows and trailer_definir_som swaps to
// the audio playlist at the same second instead of restarting.
static void trailerPedido(const char *u) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  if (trailer_aberto()) { trailer_abrir(u, tela, 0, 1); trailer_definir_som(1); }
  else trailer_abrir(u, tela, 1, 1);
}


void detail_desenhar(Uint32 agora) {
  desenharDetalhe(agora);
  if (aberto) trailer_desenhar_ajuda(1.0f);
  if (aberto && semTrailerAte && (int)(semTrailerAte - agora) > 0) {
    TxtLinha l = txt_linha(TXT_BODY, i18n("Nenhum trailer encontrado para este título."),
                           245, 245, 245, 255);
    TxtLinha m = txt_linha_corta(TXT_CAPTION, semTrailerPorque, 190, 193, 200, 255, NV_TELA_W - 240.0f);
    float w = (semTrailerPorque[0] && m.w > l.w ? m.w : l.w);
    float h = l.h + (semTrailerPorque[0] ? m.h + 10.0f : 0.0f);
    GfxRect r = { (NV_TELA_W - w) * .5f - 36, NV_TELA_H - 150 - h, w + 72, h + 36 };
    gfx_cor(r, semTrailerPorque[0] ? .12f : .5f, .08f, .08f, .09f, .92f);
    txt_desenhar_alpha(l, (NV_TELA_W - l.w) * .5f, r.y + 18, 1.f);
    if (semTrailerPorque[0]) txt_desenhar_alpha(m, (NV_TELA_W - m.w) * .5f, r.y + 18 + l.h + 10.0f, 1.f);
  }
  if (!aberto || !bloqueioAte || (int)(bloqueioAte - agora) <= 0) return;
  TxtLinha l = txt_linha(TXT_BODY, i18n("Bloqueado pela classificação máxima deste perfil."),
                         245, 245, 245, 255);
  GfxRect r = { (NV_TELA_W - l.w) * .5f - 36, NV_TELA_H - 170, l.w + 72, l.h + 36 };
  gfx_cor(r, .5f, .08f, .08f, .09f, .92f);
  gfx_anel(r, .5f, 2, .9f, .3f, .3f, .9f);
  txt_desenhar_alpha(l, r.x + 36, r.y + 18, 1.f);
}

int detail_pediu_reproduzir(void) { int v = pedReproduzir; pedReproduzir = 0; return liberar(v); }
// Playback request coming from OUTSIDE the screen (OK on the "Continuar
// assistindo" card, issue #93): the next frame falls into the same branch of
// detail_pediu_reproduzir in app.c, with the page already open underneath.
void detail_pedir_reproduzir(void) { pedReproduzir = 1; }
void detail_pedir_do_inicio(void) { pedDoInicio = 1; }
int detail_pediu_abrir(void) { int v = pedAbrir; pedAbrir = -1; return v; }
int detail_pediu_assistido(void) { int v = pedAssistido; pedAssistido = 0; return v; }
int detail_pediu_marcar(void)     { int v = pedMarcar;     pedMarcar = 0;     return v; }
int detail_pediu_fontes(void)     { int v = pedFontes;     pedFontes = 0;     return liberar(v); }
// "Reproduzir desde o inicio" (Play from the beginning) still falls into the
// same path as the primary: the router only knows how to open the player at
// the saved point. Consuming the request here keeps it from hanging around.
int detail_pediu_do_inicio(void)  { int v = pedDoInicio;   pedDoInicio = 0;   return liberar(v); }

// Once per request: the page left through the TOP and wants the top bar in its
// place. app.c reads it after detail_aberto() turns 0.
int detail_pediu_menu(void) { int v = pediuMenu; pediuMenu = 0; return v; }
