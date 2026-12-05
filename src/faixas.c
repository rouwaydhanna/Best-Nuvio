#include "faixas.h"
#include "idioma.h"
#include "player.h"
#include "video.h"
#include "addons.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "legenda.h"
#include "mkvass.h"
#include "assrender.h"
#include "ajustes.h"
#include "catalogo.h"
#include "linguas.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

// The webOS Enhanced panel is 640px wide and sits 64px from the right edge.
#define FX_LINHA   76.0f
#define FX_X       1216.0f
#define FX_W       640.0f
#define FX_MAX_GRUPOS (LEG_MAX + 2)

static int aberta, coluna, foco[3];
// Scrolling of audio and style; languages and subtitle options have their own windows.
static int rolagem[3];
// How many lines fit in the panel. Computed at draw time (it depends on the height
// chosen there) and read by the key handling, which runs earlier.
static int visiveis = 8;
static void ajustarRolagem(void);
static float anim;
static int paginaEstilo, paginaMix, focoCabecalho, focoIdioma, focoOpcao, focoOpcoes;
static int rolagemIdioma, rolagemOpcao;
static int estiloLado = -1;
static int syncFala, syncCapturado, syncN, syncFoco, syncAviso;
static int syncDeslocamento, syncInicio, syncTotal;
static double syncTempo;
static LegendaCue syncCues[7];

static int carregarFalas(int deslocamento) {
  return legenda_falas(player_leg_tempo_arquivo(syncTempo),
                       deslocamento, syncCues, 7, &syncFoco,
                       &syncInicio, &syncTotal);
}

static void corFocoFaixa(float *r, float *g, float *b) {
  float ar, ag, ab, lum, k = 0.74f;
  ajustes_acento(&ar, &ag, &ab);
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

// Which EXTERNAL subtitle (OpenSubtitles) is in effect, as an index into the
// combined list — or -1 when the active one is embedded or there is none.
//
// This lives here and not in video.c because the pipeline does not return that
// information: video_legenda_externa sends setSubtitleSource with the URL and
// video.c's legAtual stays untouched, pointing to the previous EMBEDDED
// subtitle. Without this variable, choosing an OpenSubtitles subtitle made the
// "active" mark land on another row (or on "Desativada" (Off)) and the sheet
// reopened with focus in the wrong place — the right subtitle played, only the sheet
// lied about which one it was.
static int legExterna = -1;

// EMBEDDED TEXT SUBTITLE THROUGH THE OVERLAY (#92). `legOverlay` is the index of
// the embedded track whose text mkvass.c is harvesting from the MKV by Range for the
// app's overlay to draw. The TV keeps drawing until the current stretch is
// published; only then does the app turn off the native renderer. In that state,
// video_legenda_atual() says -1 and the sheet needs legOverlay to mark the
// right track as active. Same reason as legExterna above.
//
// `legOverlayNoGo` is the track mkvass GAVE UP on (file without a subtitle index,
// server without Range): the sheet went back to handing the track to the pipeline
// and shows the reason; choosing the same track again goes straight to the pipeline,
// without trying once more.
//
// On LG the native player is muted while the app collects and composes the track;
// on no-go, the selection goes back to uMS. ON SAMSUNG THIS BRANCH DOES NOT RUN:
// video_tizen.c does not fill in `codec`, so ehAss is always false there and the track
// goes to AVPlay, whose text the player draws through onsubtitlechange (#122).
static int legOverlay = -1, legOverlayNoGo = -1;

// Embedded track chosen BEFORE the header probe returns (#92, webOS
// 25). Without the probe the codec and the ordinal are unknown, and 1.4.2 sent the
// track to the TV IN SILENCE — no log, no warning — and there it stayed: it was the "on
// and off, half the sentence" from the report, on a TV where the buffer took a while to
// reach the 20 s that triggered the probe. Now the track goes to the TV only WHILE the
// probe runs (fired immediately); when it returns, faixas_atualizar decides
// and says in the log why it stayed where it did.
static int legOverlayEsperando = -1;

// AUTOMATIC SUBTITLE OF THE SESSION (#129): 1 from the start of a playback until
// the decision (turned on, there was nothing to turn on, or the person chose in the sheet).
// `legAutoDesde` is the moment the video became ready, the base of the deadlines.
static int legAuto;
static Uint32 legAutoDesde;

// TRANSIENT NO-GO x DEFINITIVE. A Range that failed (network, timeout, 5xx,
// CDN brake, the server that returned the whole file once) is not
// a reason to hand the track to the TV FOR GOOD: mkvass tries again with backoff
// (mkvass_recuo_ms: 2, 5, 15, 30, 60 s...), WITH NO LIMIT while the track is
// chosen. For the first MKVASS_TENTATIVAS_OVERLAY attempts the overlay keeps what
// it has already harvested; from then on (or right away, if it harvested nothing) the TV draws FOR THE
// TIME BEING (`legOverlayTV`) and, when an attempt delivers new
// speech again, the track goes back to the app. Only the definitive (not MKV, codec, no index,
// Range refused again, definitive HTTP refusal) hands the track back for good, with the
// reason in the log and in the notice. Counted per track CHOICE; `legOverlayFalhas`
// resets when new speech arrives (`legOverlayColhidos` is the mark).
//
// #92, 1.4.5: three failures in a row gave "the TV will draw (network failure)"
// and the track stayed on the TV — which cuts off half the lines — until the end of the episode.
static int legOverlayFalhas, legOverlayRecusas, legOverlayNoGoEstado;
static int legOverlayTV, legOverlayColhidos;
int faixas_legenda_embutida_na_tv(void) { return legOverlay >= 0 && legOverlayTV; }
static Uint32 legOverlayRetomar;       // 0 = nada agendado

static int ehAss(const VideoFaixa *f) {
  return f && (!strncmp(f->codec, "S_TEXT/ASS", 10) || !strncmp(f->codec, "S_TEXT/SSA", 10));
}

static int ehTextoSimples(const VideoFaixa *f) {
  return f && !strcmp(f->codec, "S_TEXT/UTF8");
}

static int ehOverlay(const VideoFaixa *f) { return ehAss(f) || ehTextoSimples(f); }

// Starts harvesting the embedded track `i` (ordinal `ord` in the file). The TV
// keeps drawing until the overlay has the current stretch ready.
static void overlayAssumir(int i, int ord) {
  const VideoFaixa *f = video_legenda(i);
  // Enhanced only hides the native renderer AFTER having usable cues.
  // Range can take seconds on the CDN: keep the track selected during that time.
  if (video_legenda_atual() != i) video_escolher_legenda(i);
  mkvass_iniciar_ordinal(video_url_atual(), ord);
  legOverlay = i;
  legOverlayFalhas = legOverlayRecusas = 0; legOverlayRetomar = 0;
  legOverlayTV = 1; legOverlayColhidos = 0;
  printf("[legenda] faixa %d (%s, %s) -> app: ordinal %d; TV ate a janela ficar pronta\n",
         i, f ? f->rotulo : "?", f ? f->codec : "?", ord);
  fflush(stdout);
}

// Why the embedded track `i` does NOT go to the app's overlay. One string, so the
// log and the sheet do not diverge.
static const char *motivoTV(int i) {
  const VideoFaixa *f = video_legenda(i);
  int sond = video_mkv_sondado();
  if (!f) return "faixa inexistente";
  if (!video_url_atual()[0]) return "sem URL da fonte";
  if (i == legOverlayNoGo) return "mkvass ja desistiu desta faixa nesta sessao";
  if (sond == 2) return "fonte nao e MKV (nao ha sonda)";
  if (sond == 0) return "sonda do cabecalho ainda nao voltou";
  if (!f->codec[0]) return "sonda voltou sem par para esta faixa (ver [mkv] legendas da TV x arquivo)";
  if (!ehOverlay(f)) return "codec de legenda nao suportado pelo overlay";
  if (video_legenda_ordinal_mkv(i) < 0) return "sem ordinal no arquivo";
  return "?";
}

// Called when a new playback session starts: the external subtitle belongs to the
// session, not to the device. Without this, the next title would open the sheet marking
// as active a subtitle that was not chosen for it.
void faixas_reiniciar(void) {
  legExterna = -1; legOverlay = legOverlayNoGo = legOverlayEsperando = -1; aberta = 0;
  syncFala = 0;
  legOverlayFalhas = legOverlayRecusas = legOverlayNoGoEstado = 0; legOverlayRetomar = 0;
  legOverlayTV = legOverlayColhidos = 0;
  mkvass_parar(); legenda_desligar();
  legAuto = 1; legAutoDesde = 0;
}

// Index of the subtitle the sheet should mark as ACTIVE.
static int legendaAtiva(void) {
  if (legExterna >= 0) return legExterna;
  if (legOverlay >= 0) return legOverlay;
  return video_legenda_atual();
}

// Separate panels: 0 = Audio, 1 = Subtitles. Each has a header and pages.
static int modo;
// The subtitle panel has languages and tracks stacked; Style is another page.
#define FX_COL_ESTILO 2
#define FX_N_ESTILO   10

typedef struct { char codigo[32]; char nome[72]; int total; } FxGrupo;
static FxGrupo grupos[FX_MAX_GRUPOS];
static int nGrupos;

static int prioridadeGrupo(const FxGrupo *grupo) {
  const char *primeiro = ling_legenda(), *segundo = ling_legenda2();
  if (primeiro && *primeiro && strcasecmp(primeiro, "none")) {
    if (!strcasecmp(grupo->codigo, ling_grupo_codigo(primeiro))) return 0;
    if (ling_casa(grupo->codigo, primeiro)) return 1;
  }
  if (segundo && *segundo && strcasecmp(segundo, "none")) {
    if (!strcasecmp(grupo->codigo, ling_grupo_codigo(segundo))) return 2;
    if (ling_casa(grupo->codigo, segundo)) return 3;
  }
  return !strcmp(grupo->codigo, "und") ? 5 : 4;
}

static void montarGrupos(void) {
  char focoAnterior[32] = "";
  if (focoIdioma >= 0 && focoIdioma < nGrupos)
    snprintf(focoAnterior, sizeof focoAnterior, "%s", grupos[focoIdioma].codigo);
  nGrupos = 1;
  memset(grupos, 0, sizeof grupos);
  snprintf(grupos[0].nome, sizeof grupos[0].nome, "%s", i18n("Desativada"));
  if (video_n_legenda() > 0) {
    snprintf(grupos[1].codigo, sizeof grupos[1].codigo, "embedded");
    snprintf(grupos[1].nome, sizeof grupos[1].nome, "%s", i18n("Embutidas"));
    grupos[1].total = video_n_legenda();
    nGrupos++;
  }
  for (int i = 0; i < addons_n_legendas(); i++) {
    const Legenda *l = addons_legenda(i);
    const char *cod = l ? l->idioma : "";
    if (!cod || !*cod) cod = "und";
    // The favorites filter limits external searches. The selected track
    // stays visible so the sheet never looks like it lost the selection.
    if (!ling_legenda_visivel(cod) && video_n_legenda() + i != legendaAtiva()) continue;
    cod = ling_grupo_codigo(cod);
    int g;
    for (g = video_n_legenda() > 0 ? 2 : 1; g < nGrupos; g++)
      if (!strcasecmp(grupos[g].codigo, cod)) break;
    if (g == nGrupos) {
      if (nGrupos >= FX_MAX_GRUPOS) continue;
      snprintf(grupos[g].codigo, sizeof grupos[g].codigo, "%s", cod);
      snprintf(grupos[g].nome, sizeof grupos[g].nome, "%s",
               !strcmp(cod, "und") ? i18n("Idioma desconhecido") : i18n(ling_nome(cod)));
      nGrupos++;
    }
    grupos[g].total++;
  }
  // Off, Embedded, preferred languages and then the rest in alphabetical
  // order. Unknown goes last.
  for (int i = video_n_legenda() > 0 ? 2 : 1; i < nGrupos; i++) {
    FxGrupo atual = grupos[i];
    int j = i;
    while (j > (video_n_legenda() > 0 ? 2 : 1)) {
      int pa = prioridadeGrupo(&atual), pb = prioridadeGrupo(&grupos[j-1]);
      if (pa > pb || (pa == pb && strcasecmp(atual.nome, grupos[j-1].nome) >= 0)) break;
      grupos[j] = grupos[j-1];
      j--;
    }
    grupos[j] = atual;
  }
  if (focoAnterior[0])
    for (int g = 0; g < nGrupos; g++)
      if (!strcmp(focoAnterior, grupos[g].codigo)) { focoIdioma = g; break; }
  if (focoIdioma >= nGrupos) focoIdioma = nGrupos - 1;
}

static int grupoDaFaixa(int i) {
  const Legenda *l;
  const char *cod;
  if (i < 0) return 0;
  if (i < video_n_legenda()) return video_n_legenda() > 0 ? 1 : 0;
  l = addons_legenda(i - video_n_legenda());
  cod = l ? l->idioma : "";
  if (!cod || !*cod) cod = "und";
  cod = ling_grupo_codigo(cod);
  for (int g = video_n_legenda() > 0 ? 2 : 1; g < nGrupos; g++)
    if (!strcasecmp(grupos[g].codigo, cod)) return g;
  return 0;
}

static int faixaDaOpcao(int grupo, int opcao) {
  if (grupo <= 0 || grupo >= nGrupos) return -1;
  if (video_n_legenda() > 0 && grupo == 1)
    return opcao >= 0 && opcao < video_n_legenda() ? opcao : -1;
  for (int i = video_n_legenda(); i < video_n_legenda() + addons_n_legendas(); i++) {
    if (grupoDaFaixa(i) != grupo) continue;
    if (opcao-- == 0) return i;
  }
  return -1;
}

static int nLinhas(int col);

void faixas_abrir(void) { faixas_abrir_em(0); }

// Opens the panel requested by the player's icon, on the tracks page.
void faixas_abrir_em(int col) {
  int n;
  aberta = 1;
  modo = (col == 1) ? 1 : 0;
  coluna = modo;                 // audio -> col 0; legenda -> col 1
  paginaEstilo = paginaMix = 0;
  syncFala = 0;
  estiloLado = -1;
  focoCabecalho = !modo && video_n_audio() == 0;
  rolagemIdioma = rolagemOpcao = 0;
  montarGrupos();
  focoIdioma = grupoDaFaixa(legendaAtiva());
  focoOpcoes = focoIdioma > 0;
  focoOpcao = 0;
  for (int i = 0; i < grupos[focoIdioma].total; i++)
    if (faixaDaOpcao(focoIdioma, i) == legendaAtiva()) { focoOpcao = i; break; }
  foco[0] = video_audio_atual();
  // The subtitle may be off (-1); the first row of the column is always
  // "Desativada" (Off), so the list index is shifted by one.
  foco[1] = legendaAtiva() + 1;
  // The sheet may open while the video and several searches are still competing for RAM.
  // The MKV probe continues on the first use of an embedded track (aplicar),
  // when codec/ordinal are actually needed to play it.
  if (modo) txt_podar_inativas(120);
  // Clamp on both columns. The subtitle list GROWS during the session (the ones from
  // OpenSubtitles arrive later) and the audio one only exists after sourceInfo:
  // keeping an index from before and reopening without checking puts focus outside the vector.
  { int c; for (c = 0; c < 3; c++) {
      n = nLinhas(c);
      if (foco[c] >= n) foco[c] = n > 0 ? n - 1 : 0;
      if (foco[c] < 0)  foco[c] = 0;
    rolagem[c] = 0;
    } }
}

int faixas_aberta(void) { return aberta; }

static int nLegendas(void) {
  int n = video_n_legenda() + addons_n_legendas();
  return n;
}

static int nLinhas(int col) {
  if (col == FX_COL_ESTILO) return FX_N_ESTILO;
  if (col == 0) { int n = video_n_audio(); return n; }
  return nLegendas() + 1;   // +1 pela linha "Desativada"
}

// --- STYLE COLUMN ------------------------------------------------------------
//
// Eight "label: value" rows. OK cycles the value and applies it RIGHT AWAY. The last
// row restores the whole set without requiring dozens of remote presses.
static const char *const EST_ROT[FX_N_ESTILO] = {
  "Tamanho", "Negrito", "Cor", "Opacidade", "Fundo", "Posição", "Contorno", "Atraso",
  "Sincronizar por fala", "Restaurar padrão"
};
static const char *const EST_FUNDO[5] = { "Nenhum", "Escuro 25%", "Escuro 50%",
                                          "Escuro 75%", "Escuro 100%" };
static const char *const EST_OPAC[4]  = { "100%", "75%", "50%", "25%" };

static void valorEstilo(int linha, char *dst, size_t tam) {
  const VideoLegendaEstilo *e = player_leg_estilo();
  switch (linha) {
    case 0:
      snprintf(dst, tam, "%d%%", e->tamanho);
      break;
    case 1: snprintf(dst, tam, "%s", i18n(e->negrito ? "Ligado" : "Desligado")); break;
    case 2: snprintf(dst, tam, "%s", VIDEO_LEG_CORES_PT[e->cor % VIDEO_LEG_NCORES]); break;
    case 3: snprintf(dst, tam, "%s", EST_OPAC[e->opacidade > 3 ? 3 : e->opacidade]); break;
    case 4: snprintf(dst, tam, "%s", EST_FUNDO[e->fundo > 4 ? 4 : e->fundo]); break;
    case 5: snprintf(dst, tam, "%d", e->posicao); break;
    case 6: snprintf(dst, tam, "%s", i18n(e->borda ? "Ligado" : "Desligado")); break;
    case 7: {
      int a = e->atrasoMs;
      if (!a) snprintf(dst, tam, "0 s");
      else    snprintf(dst, tam, "%+.2f s", a / 1000.0f);
      break; }
    case 8: snprintf(dst, tam, "%s", i18n("Abrir")); break;
    default: snprintf(dst, tam, "Aplicar"); break;
  }
}

static int voltaIndice(int valor, int delta, int n) {
  return (valor + delta + n) % n;
}

static void ajustarEstilo(int linha, int dir) {
  VideoLegendaEstilo *e = player_leg_estilo();
  switch (linha) {
    case 0:
      e->tamanho += dir * 10;
      if (e->tamanho > 200) e->tamanho = 50;
      if (e->tamanho < 50) e->tamanho = 200;
      break;
    case 1: e->negrito = !e->negrito; break;
    // The chosen color applies to simple subtitles and to ASS lines.
    case 2: e->cor     = voltaIndice(e->cor,dir,VIDEO_LEG_NCORES); player_leg_estilo_tocou(PLR_LEG_COR); break;
    case 3: e->opacidade = voltaIndice(e->opacidade,dir,4); break;
    case 4: e->fundo   = voltaIndice(e->fundo,dir,5); break;
    case 5:
      e->posicao += dir * 5;
      if (e->posicao < -20) e->posicao = -20;
      if (e->posicao > 50) e->posicao = 50;
      break;
    case 6: e->borda   = e->borda ? 0 : 2; break;
    // The range and the step follow Enhanced. At the edge we keep the value, without
    // jumping from +180 s to -180 s when pressing once more.
    case 7:
      e->atrasoMs += dir * 100;
      if (e->atrasoMs > 180000) e->atrasoMs = 180000;
      if (e->atrasoMs < -180000) e->atrasoMs = -180000;
      break;
    case 8: return;
    default:
      *e = (VideoLegendaEstilo){ 100, 0, 0, 5, 2, 0, 0, 0 };
      // Restore the app's default style.
      player_leg_estilo_tocou(PLR_LEG_NADA);
      break;
  }
  player_leg_estilo_mudou();
}

// Label of row `i` of the subtitle column. Up to video_n_legenda() they are the
// embedded ones; after that come the OpenSubtitles ones.
static const char *rotuloLegenda(int i, const char **marca) {
  int emb = video_n_legenda();
  *marca = NULL;
  if (i < emb) {
    const VideoFaixa *f = video_legenda(i);
    // "ASS" BADGE (#92): the S_TEXT/ASS track is the one the TV's pipeline draws
    // without position and swallowing simultaneous events. Saying so in the sheet is what
    // lets the person prefer an external subtitle while the embedded
    // track does not go through its own overlay.
    if (i == legOverlayEsperando)
      *marca = i18n("Incorporada (lendo o \xc3\xadndice do arquivo\xe2\x80\xa6)");
    else if (ehOverlay(f)) {
      if (i == legOverlay) {
        int e = mkvass_estado();
        *marca = legOverlayTV
               ? i18n("A TV desenha por enquanto (o app tenta de novo\xe2\x80\xa6)")
               : legOverlayRetomar
               ? i18n("Incorporada (desenhada pelo app, tentando de novo\xe2\x80\xa6)")
               : e == MKVASS_PREPARANDO
               ? i18n("Incorporada (lendo o \xc3\xadndice do arquivo\xe2\x80\xa6)")
               : mkvass_varredura()
               ? i18n("Incorporada (desenhada pelo app, varrendo o arquivo)")
               : i18n("Incorporada (desenhada pelo app)");
      } else if (i == legOverlayNoGo) {
        int e = legOverlayNoGoEstado;
        *marca = e == MKVASS_NOGO_SEM_RANGE ? i18n("A TV desenha (servidor sem Range)")
               : e == MKVASS_NOGO_HTTP     ? i18n("A TV desenha (o servidor recusou)")
               : e == MKVASS_NOGO_NAO_MKV  ? i18n("A TV desenha (a fonte n\xc3\xa3o \xc3\xa9 MKV)")
               : e == MKVASS_NOGO_FAIXA    ? i18n("A TV desenha (formato incompat\xc3\xadvel)")
               : i18n("A TV desenha (arquivo sem \xc3\xadndice)");
      } else
        *marca = ehAss(f) ? i18n("Incorporada \xc2\xb7 ASS") : i18n("Incorporada \xc2\xb7 texto");
    }
    return f ? f->rotulo : "";
  }
  { const Legenda *l = addons_legenda(i - emb);
    if (!l) return "";
    *marca = l->provedor[0] ? l->provedor : "Legenda";
    return l->rotulo; }
}

// Turns on subtitle `i` of the combined list (-1 turns off; embedded first, then
// the addon ones). It is the sheet's OK, and also what the automatic subtitle uses: the
// two must go through the same path, otherwise an ASS track chosen on its own would
// go to the TV without the overlay and without the log line the sheet leaves.
static void escolherLegenda(int i) {
  player_leg_sincronizacao_limpar();
  {
    int emb = video_n_legenda();
    const VideoFaixa *fe = (i >= 0 && i < emb) ? video_legenda(i) : NULL;
    int vaiAoApp = fe && ehOverlay(fe) && i != legOverlayNoGo && video_url_atual()[0] &&
                   video_legenda_ordinal_mkv(i) >= 0;
    // Any choice ends the previous harvest: the mkvass thread must not
    // keep delivering to the overlay a track the person just switched away from.
    // EXCEPT when the choice goes to the overlay: mkvass_iniciar_ordinal already swaps the
    // generation (the old thread exits on its own) and, if it is the PRE-FETCH track (#92,
    // v1.4.7), adopts the live thread with what it already read before the video — stopping
    // here would throw that away.
    if (!vaiAoApp) mkvass_parar();
    legOverlay = -1; legOverlayEsperando = -1; legOverlayRetomar = 0; legOverlayTV = 0;
    if (i < 0)        { video_escolher_legenda(-1); legenda_desligar(); legExterna = -1; }
    else if (i < emb) {
      const VideoFaixa *f = video_legenda(i);
      int ord = video_legenda_ordinal_mkv(i);
      legenda_desligar(); legExterna = -1;
      // TEXT TRACK: the app's overlay takes over. The pipeline keeps the subtitle
      // off and mkvass harvests the MKV text ahead of the playhead; if it
      // declares no-go, faixas_atualizar hands the track back to the pipeline. A
      // track we have already given up on goes straight to the pipeline.
      //
      // BY ORDINAL ON BOTH TARGETS (#92). On LG this passed f->numero — the
      // TV's trackNum — as if it were the Matroska TrackNumber, and the overlay
      // harvested the track of another language. The ordinal is resolved against the
      // TrackEntry in the header probe.
      //
      // NO ORDINAL YET (probe has not returned): the track goes to the TV for now,
      // the probe is fired right away and faixas_atualizar switches to the overlay when
      // it comes back with the pair. NEVER in silence: every path leaves a line
      // "[legenda] faixa N -> TV: reason" — it is the line that was missing in #92 to
      // tell "the app gave up" from "the TV draws badly".
      if (vaiAoApp)
        overlayAssumir(i, ord);
      else {
        const char *motivo = motivoTV(i);
        if (f && i != legOverlayNoGo && video_url_atual()[0] && video_mkv_sondado() == 0) {
          legOverlayEsperando = i;
          video_sondar_mkv_agora();
        }
        printf("[legenda] faixa %d (%s, codec=%s) -> TV: %s\n", i, f ? f->rotulo : "?",
               f && f->codec[0] ? f->codec : "?", motivo);
        fflush(stdout);
        video_escolher_legenda(i);
      }
    }
    else {
      const Legenda *l = addons_legenda(i - emb);
      // Only marks as active if there was something to apply: without the URL uMS receives
      // nothing, and the sheet would say "active" over a subtitle that never went up.
      if (l) {
        /* The font and the 16 sizes are now ours, not the webOS firmware's. */
        video_escolher_legenda(-1); legenda_carregar(l->url); legExterna = i;
      }
    }
  }
}

static void aplicar(void) {
  if (coluna == 0) {
    if (video_n_audio() > 0) video_escolher_audio(foco[0]);
  } else {
    // The person chose: the automatic one no longer interferes in this session, not even if the
    // choice was "Desativada" (Off).
    legAuto = 0;
    escolherLegenda(foco[1] - 1);
  }
}

// AUTOMATIC SUBTITLE (#129). Runs every frame while `legAuto` is up,
// and only decides when it can decide well (ling_legenda_auto). The deadlines exist
// because the two lists may never "close": the MKV probe only fires with a
// healthy buffer, and on a slow source that takes a while; the subtitle thread queries
// each addon with a 25 s ceiling. Once the deadline passes, it decides with what there is.
#define FX_AUTO_EMB_MS  30000u   // espera pelos idiomas das embutidas
#define FX_AUTO_FIM_MS  60000u   // gives up for good: a subtitle turning on at minute 5 is unsettling
static void legendaAutomatica(Uint32 agora) {
  const char *emb[NV_FAIXA_MAX], *add[LEG_MAX];
  const CatItem *ci;
  int nEmb, nAdd = 0, embFechado, addFechado = 1, i, r;
  Uint32 passou;
  if (!legAuto || aberta || !player_aberto() || !player_com_video()) return;
  // A live channel has no addon subtitle nor worthwhile language in the file.
  if (player_id_canal()[0]) { legAuto = 0; return; }
  // The track list only exists after sourceInfo (LG) / lerFaixas (Tizen).
  // Before it, the probe "has already returned" for lack of a pending request (see
  // video_mkv_sondado) and the embedded ones would look closed and empty.
  if (!legAutoDesde) legAutoDesde = agora | 1u;
  passou = agora - legAutoDesde;
  if (!video_n_audio() && !video_n_legenda() && passou < 8000u) return;
  nEmb = video_n_legenda();
  if (nEmb > NV_FAIXA_MAX) nEmb = NV_FAIXA_MAX;
  for (i = 0; i < nEmb; i++) { const VideoFaixa *f = video_legenda(i); emb[i] = f ? f->idioma : ""; }
  embFechado = video_mkv_sondado() != 0 || passou >= FX_AUTO_EMB_MS;
  // Only trusts the addons' list when it is for THIS title: without imdb the app
  // requests no subtitle at all (app.c), and whatever is in memory belongs to the previous one.
  ci = cat_item(player_indice());
  if (ci && ci->imdb[0]) {
    nAdd = addons_n_legendas();
    if (nAdd > LEG_MAX) nAdd = LEG_MAX;
    for (i = 0; i < nAdd; i++) { const Legenda *l = addons_legenda(i); add[i] = l ? l->idioma : ""; }
    addFechado = addons_legendas_prontas();
  }
  if (passou >= FX_AUTO_FIM_MS) embFechado = addFechado = 1;
  r = ling_legenda_auto(ling_legenda(), emb, nEmb, embFechado, add, nAdd, addFechado);
  if (r == LING_AUTO_ESPERA) return;
  legAuto = 0;
  if (r == LING_AUTO_NADA) {
    if (ling_legenda()[0] && strcasecmp(ling_legenda(), "none"))
      printf("[legenda] automatica: nada em '%s' (%d embutida(s), %d de addon)\n",
             ling_legenda(), nEmb, nAdd);
    fflush(stdout);
    return;
  }
  // It is already on (the file marked the track as default): don't turn it on again — unless
  // it is ASS with the TV drawing: then the app's overlay takes over, which is the
  // reason for #92 (and what adopts the pre-fetch done before the video).
  if (r == legendaAtiva() &&
      !(r < nEmb && legOverlay != r && ehOverlay(video_legenda(r)) && video_legenda_ordinal_mkv(r) >= 0))
    return;
  printf("[legenda] automatica: '%s' -> %s %d (%s) aos %u ms\n", ling_legenda(),
         r < nEmb ? "embutida" : "addon", r < nEmb ? r : r - nEmb,
         r < nEmb ? emb[r] : add[r - nEmb], (unsigned)passou);
  fflush(stdout);
  escolherLegenda(r);
}

void faixas_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberta || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (syncFala) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
      syncFala = 0;
    } else if (!syncCapturado && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
      // Capture on the same clock that draws the subtitle. posSeg alone is the
      // pipeline's last sample and may lag by a whole update.
      syncTempo = player_posicao_legenda_seg();
      syncDeslocamento = 0;
      syncN = carregarFalas(syncDeslocamento);
      syncAviso = syncN == 0;
      if (syncN) syncCapturado = 1;
    } else if (syncCapturado) {
      int passo = k == SDLK_UP ? -1 : k == SDLK_DOWN ? 1
                : k == SDLK_LEFT || k == SDLK_PAGEUP ? -7
                : k == SDLK_RIGHT || k == SDLK_PAGEDOWN ? 7 : 0;
      if (passo) {
        int anterior = syncInicio + syncFoco;
        syncN = carregarFalas(syncDeslocamento + passo);
        if (syncN) {
          syncDeslocamento += syncInicio + syncFoco - anterior;
          syncAviso = 0;
        } else {
          syncCapturado = 0;
          syncAviso = 1;
        }
      } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
        // legenda_cues queries position + delay: this is the inverse signal of the
        // HTML delay. We compensate 300 ms of reaction time to the remote.
        int ajuste;
        ajuste = player_leg_sincronizar_fala(syncTempo, syncCues[syncFoco].inicio);
        if (!ajuste) { syncAviso = 3; return; }
        player_toast(i18n(ajuste == 2
          ? "Deriva da legenda corrigida. Repita em outra parte se necessário."
          : "Atraso corrigido. Repita mais adiante para corrigir o FPS."), 4500);
        syncFala = 0;
      }
    }
    return;
  }
  montarGrupos();
  if (focoIdioma <= 0 || !grupos[focoIdioma].total) focoOpcoes = 0;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    if (paginaEstilo || paginaMix) {
      paginaEstilo = paginaMix = 0;
      focoCabecalho = !modo && video_n_audio() == 0;
      coluna = modo;
    } else aberta = 0;
    return;
  }
  if (focoCabecalho) {
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (modo) { paginaEstilo = !paginaEstilo; coluna = paginaEstilo ? FX_COL_ESTILO : 1; estiloLado = -1; }
      else paginaMix = !paginaMix;
      focoCabecalho = 0;
      return;
    }
    if (k == SDLK_DOWN && (modo || (video_n_audio() > 0 && !paginaMix))) focoCabecalho = 0;
    return;
  }
  if (paginaMix) {
    if (k == SDLK_UP) focoCabecalho = 1;
    return;
  }
  if (paginaEstilo) {
    if (k == SDLK_UP) {
      if (foco[FX_COL_ESTILO] > 0) foco[FX_COL_ESTILO]--;
      else focoCabecalho = 1;
    } else if (k == SDLK_DOWN && foco[FX_COL_ESTILO] < FX_N_ESTILO - 1)
      foco[FX_COL_ESTILO]++;
    else if (k == SDLK_LEFT) {
      estiloLado = -1;
      if (foco[FX_COL_ESTILO] == 7) ajustarEstilo(7, -1);
    }
    else if (k == SDLK_RIGHT) {
      estiloLado = 1;
      if (foco[FX_COL_ESTILO] == 7) ajustarEstilo(7, 1);
    }
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (foco[FX_COL_ESTILO] == 8) {
        syncFala = 1; syncCapturado = syncN = syncAviso = 0;
        syncDeslocamento = syncInicio = syncTotal = 0;
      } else ajustarEstilo(foco[FX_COL_ESTILO],estiloLado);
    }
    ajustarRolagem();
    return;
  }
  if (!modo) {
    coluna = 0;
    if (k == SDLK_UP) {
      if (foco[0] > 0) foco[0]--;
      else focoCabecalho = 1;
    } else if (k == SDLK_DOWN && foco[0] < nLinhas(0) - 1) foco[0]++;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) aplicar();
    ajustarRolagem();
    return;
  }
  coluna = 1;
  if (k == SDLK_UP) {
    if (focoOpcoes) {
      if (focoOpcao > 0) focoOpcao--;
      else focoOpcoes = 0;
    } else if (focoIdioma > 0) { focoIdioma--; focoOpcao = rolagemOpcao = 0; }
    else focoCabecalho = 1;
  } else if (k == SDLK_DOWN) {
    if (focoOpcoes) {
      if (focoIdioma > 0 && focoOpcao < grupos[focoIdioma].total - 1) focoOpcao++;
    } else if (focoIdioma < nGrupos - 1) {
      focoIdioma++; focoOpcao = rolagemOpcao = 0;
    } else if (focoIdioma > 0) focoOpcoes = 1;
  } else if (k == SDLK_RIGHT) {
    if (focoIdioma > 0) focoOpcoes = 1;
  } else if (k == SDLK_LEFT) focoOpcoes = 0;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    int faixa;
    if (focoOpcoes) faixa = faixaDaOpcao(focoIdioma, focoOpcao);
    else faixa = focoIdioma ? faixaDaOpcao(focoIdioma, 0) : -1;
    if (faixa >= -1 && (faixa >= 0 || !focoIdioma)) {
      foco[1] = faixa + 1;
      aplicar();
      if (!focoOpcoes && faixa >= 0) { focoOpcoes = 1; focoOpcao = 0; }
    }
  }
}

static const char *motivoNoGo(int e) {
  return e == MKVASS_NOGO_NAO_MKV    ? "nao e MKV"
       : e == MKVASS_NOGO_SEM_RANGE  ? "servidor sem Range"
       : e == MKVASS_NOGO_FAIXA      ? "formato de legenda incompatível"
       : e == MKVASS_NOGO_SEM_INDICE ? "sem indice da faixa"
       : e == MKVASS_NOGO_SEM_REL    ? "sem CueRelativePosition"
       : e == MKVASS_NOGO_REDE       ? "rede"
       : e == MKVASS_NOGO_HTTP       ? "servidor recusou"
       : e == MKVASS_NOGO_RESTO      ? "servidor recusou o resto" : "?";
}

// The notice of the DEFINITIVE drop, with the reason mkvass saw. Before, every
// no-go that was not "no Range" or "network" said "file without index".
static void avisarQueda(int e) {
  char b[160]; int http = 0;
  mkvass_ultima_falha(&http, NULL);
  if (e == MKVASS_NOGO_HTTP && http > 0)
    snprintf(b, sizeof b, i18n("Legenda: a TV vai desenhar (o servidor recusou: HTTP %d)"), http);
  else
    snprintf(b, sizeof b, "%s",
             e == MKVASS_NOGO_SEM_RANGE ? i18n("Legenda: a TV vai desenhar (servidor sem Range)")
             : e == MKVASS_NOGO_HTTP    ? i18n("Legenda: a TV vai desenhar (o servidor recusou)")
             : e == MKVASS_NOGO_NAO_MKV ? i18n("Legenda: a TV vai desenhar (a fonte n\xc3\xa3o \xc3\xa9 MKV)")
             : e == MKVASS_NOGO_FAIXA   ? i18n("Legenda: a TV vai desenhar (formato incompat\xc3\xadvel)")
             : i18n("Legenda: a TV vai desenhar (arquivo sem \xc3\xadndice)"));
  player_toast(b, 6000);
}

void faixas_atualizar(float dt, Uint32 agora) {
  anim = anim_mola(anim, aberta ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  legendaAutomatica(agora);
  // Backoff expired: the SAME track again. The overlay was not turned off — what
  // was already harvested stays on screen, and the new thread resumes from the partial sidecar.
  if (legOverlay >= 0 && legOverlayRetomar && (Sint32)(agora - legOverlayRetomar) >= 0) {
    legOverlayRetomar = 0;
    printf("[legenda] faixa %d: nova tentativa %d do mkvass (%s)\n", legOverlay, legOverlayFalhas,
           legOverlayTV ? "a TV desenha enquanto isso" : "overlay do app mantido");
    fflush(stdout);
    // With the TV drawing, the new thread only turns the overlay back on with NEW speech: the
    // partial sidecar does not come back on top of the TV's subtitle.
    if (legOverlayTV) mkvass_retomar_segurando(); else mkvass_retomar();
  }
  // Enhanced switches renderer after installing the extracted window.
  // We check the same window in the FILE time used by the drawing (including
  // the sync adjustment), so that a seek does not show lines that are late.
  if (legOverlay >= 0) {
    int col = 0, e = mkvass_estado();
    double posArquivo = player_leg_tempo_arquivo(player_posicao_legenda_seg());
    // Entering requires slack for the network. After entering, a smaller window
    // avoids flicker between TV and app at the boundary of the next block.
    int pronta = mkvass_janela_pronta(posArquivo, legOverlayTV ? 12.0 : 2.0);
    mkvass_estatisticas(NULL, NULL, &col, NULL);
    if (!pronta && !legOverlayTV) {
      // Seek to a stretch not yet extracted: no line should arrive late.
      legOverlayTV = 1;
      video_escolher_legenda(legOverlay);
      printf("[legenda] faixa %d: janela nao pronta em %.1fs; TV assume durante a leitura\n",
             legOverlay, player_posicao_legenda_seg());
      fflush(stdout);
    } else if (pronta && legOverlayTV) {
      video_escolher_legenda(-1);
      legOverlayTV = 0;
      printf("[legenda] faixa %d: janela pronta em %.1fs (%d blocos); app assume\n",
             legOverlay, player_posicao_legenda_seg(), col);
      fflush(stdout);
    }
    if (pronta && (e == MKVASS_COMPLETO || col > legOverlayColhidos)) {
      legOverlayFalhas = 0;
      legOverlayColhidos = col;
    }
  }
  // mkvass declared no-go. Transient: schedules another attempt — always — and
  // the track stays with the app for the first ones; after that the TV draws for the time being.
  // Definitive: hands the track back to the TV pipeline for good, and the sheet says
  // why. Per-frame polling is what there is: the no-go is born on a network thread and this
  // module has no callback — and it is an integer comparison.
  if (legOverlay >= 0 && !legOverlayRetomar && mkvass_nogo()) {
    int i = legOverlay, e = mkvass_estado(), http = 0, curl = 0, col = 0;
    long recuo = mkvass_recuo_ms(e, legOverlayFalhas, legOverlayRecusas);
    mkvass_ultima_falha(&http, &curl);
    mkvass_estatisticas(NULL, NULL, &col, NULL);
    if (recuo > 0) {
      legOverlayFalhas++;
      if (e == MKVASS_NOGO_SEM_RANGE) legOverlayRecusas++;
      legOverlayRetomar = (agora + (Uint32)recuo) | 1u;
      if (col > legOverlayColhidos) legOverlayColhidos = col;
      printf("[legenda] mkvass falha PASSAGEIRA %d (%s, HTTP %d, curl %d) na faixa %d: tentativa %d em %ld ms, %s\n",
             e, motivoNoGo(e), http, curl, i, legOverlayFalhas, recuo,
             legOverlayTV ? "a TV segue desenhando por enquanto" : "overlay do app mantido");
      // LONG backoff, and said in plain words: the report's log showed
      // attempts at 2 s and 5 s hitting the same refusal.
      if (e == MKVASS_NOGO_RESTO)
        printf("[mkvass] servidor recusou o resto: esperando %ld s\n", recuo / 1000);
      fflush(stdout);
      // With nothing harvested there is nothing to keep on the overlay; after
      // MKVASS_TENTATIVAS_OVERLAY attempts with no new speech, the person has
      // already gone too long without subtitles. In both cases the TV draws FOR THE
      // TIME BEING, and the next attempt that delivers brings the track back.
      if (!legOverlayTV && (col == 0 || legOverlayFalhas > MKVASS_TENTATIVAS_OVERLAY)) {
        legOverlayTV = 1;
        printf("[legenda] faixa %d: a TV desenha POR ENQUANTO (%d colhidos), o app segue tentando\n", i, col);
        fflush(stdout);
        player_toast(i18n("Legenda: a TV desenha por enquanto (falha de rede); o app tenta de novo"), 6000);
        video_escolher_legenda(i);
      }
    } else {
      int estavaNaTV = legOverlayTV;
      legOverlay = -1; legOverlayNoGo = i; legOverlayNoGoEstado = e; legOverlayTV = 0;
      printf("[legenda] mkvass no-go %d (%s, HTTP %d, curl %d) na faixa %d: a legenda VOLTA para a TV "
             "(nativa religada)\n", e, motivoNoGo(e), http, curl, i);
      fflush(stdout);
      // On-screen notice: before, the drop was silent and the person only saw the subtitle
      // flicker and cut off, not knowing the app had given up.
      avisarQueda(e);
      // The overlay had what it harvested before giving up: it goes out, otherwise the TV and the
      // app would draw the same line.
      legenda_desligar();
      if (!estavaNaTV) video_escolher_legenda(i);
    }
  }
  // The probe came back for a track chosen before it: now it is possible to decide.
  if (legOverlayEsperando >= 0) {
    int i = legOverlayEsperando;
    const VideoFaixa *f = video_legenda(i);
    video_sondar_mkv_agora();          // if sourceInfo arrived after the choice
    if (video_mkv_sondado() != 0) {
      int ord = video_legenda_ordinal_mkv(i);
      legOverlayEsperando = -1;
      if (f && ehOverlay(f) && ord >= 0 && video_legenda_atual() == i && video_url_atual()[0]) {
        printf("[legenda] sonda voltou: faixa %d compatível, o app assume\n", i);
        overlayAssumir(i, ord);
      } else {
        printf("[legenda] sonda voltou: faixa %d (%s, codec=%s) fica na TV: %s\n", i,
               f ? f->rotulo : "?", f && f->codec[0] ? f->codec : "?", motivoTV(i));
        fflush(stdout);
        // No pair in the file is a matching failure, not the TV's: warn, so
        // the person can send the log instead of thinking the subtitle is just like that.
        if (f && !f->codec[0] && video_mkv_sondado() == 1)
          player_toast(i18n("Legenda: n\xc3\xa3o deu para casar as faixas com o arquivo; a TV desenha"), 6000);
      }
    }
  }
}

// Brings the focused row into the visible window, moving the MINIMUM: only
// when focus crosses one of the edges. Always scrolling to center would make the
// whole list move on every key, which is disorienting on a D-pad.
static void ajustarRolagem(void) {
  int n = nLinhas(coluna), f = foco[coluna], *r = &rolagem[coluna];
  if (visiveis < 1) return;
  if (f < *r) *r = f;
  else if (f >= *r + visiveis) *r = f - visiveis + 1;
  if (*r > n - visiveis) *r = n - visiveis;
  if (*r < 0) *r = 0;
}

static void linhaPainel(float x, float y, float w, const char *rot,
                         const char *sub, int focado, int ativo, int apagado,
                         float a) {
  GfxRect r = { x, y, w, 70 };
  float fr, fg, fb;
  corFocoFaixa(&fr, &fg, &fb);
  if (focado) {
    gfx_cor(r, .27f, fr, fg, fb, a);
    gfx_anel(r, .27f, 2, fr, fg, fb, a);
  } else if (ativo) gfx_cor(r, .27f, fr, fg, fb, .13f * a);
  int c = focado ? ajustes_tinta_foco() : apagado ? 128 : 245;
  int s = focado ? ajustes_tinta_foco2() : apagado ? 112 : 170;
  float textoW = w - (ativo ? 104 : 52);
  txt_desenhar_alpha(txt_linha_corta(TXT_BODY, rot, c,c,c,255,textoW),
                    x+22, y+(sub && *sub ? 6 : 19), a);
  if (sub && *sub)
    txt_desenhar_alpha(txt_linha_corta(TXT_PG_FIM, sub, s,s,s,255,textoW),
                      x+22, y+37, a);
  if (ativo)
    txt_desenhar_alpha(txt_linha(TXT_BODY,"✓",c,c,c,255),x+w-43,y+17,a);
}

static void linhaEstilo(float x, float y, float w, int i, int focado, float a) {
  char valor[64];
  int apagado = 0;
  valorEstilo(i,valor,sizeof valor);
  if (i == 8 || i == FX_N_ESTILO-1) {
    linhaPainel(x,y,w,i18n(EST_ROT[i]),valor,focado,0,apagado,a);
    return;
  }
  GfxRect menos = {x+8,y+9,52,52}, mais = {x+w-60,y+9,52,52};
  GfxRect passo[2] = {menos,mais};
  float fr,fg,fb; corFocoFaixa(&fr,&fg,&fb);
  for (int j=0;j<2;j++) {
    int sel = focado && !apagado && (j ? estiloLado>0 : estiloLado<0);
    gfx_cor(passo[j],.3f,sel?fr:.15f,sel?fg:.15f,sel?fb:.15f,
            (sel?1.f:.75f)*a);
    gfx_anel(passo[j],.3f,2,sel?fr:.8f,sel?fg:.8f,sel?fb:.8f,
              (sel?1.f:.18f)*a);
    const char *simbolo = j ? "+" : "−";
    TxtLinha t = txt_linha(TXT_BODY,simbolo,
                           sel?ajustes_tinta_foco():apagado?110:235,
                           sel?ajustes_tinta_foco():apagado?110:235,
                           sel?ajustes_tinta_foco():apagado?110:235,255);
    txt_desenhar_alpha(t,passo[j].x+(passo[j].w-t.w)*.5f,
                        passo[j].y+(passo[j].h-t.h)*.5f,a);
  }
  int c=apagado?128:245, sub=apagado?112:170;
  TxtLinha l=txt_linha_corta(TXT_BODY,i18n(EST_ROT[i]),c,c,c,255,w-160);
  txt_desenhar_alpha(l,x+(w-l.w)*.5f,y+5,a);
  l=txt_linha_corta(TXT_PG_FIM,valor,sub,sub,sub,255,w-160);
  txt_desenhar_alpha(l,x+(w-l.w)*.5f,y+38,a);
}

static int rolarPara(int focoLinha, int total, int vis, int atual) {
  if (vis < 1) return 0;
  if (focoLinha < atual) atual = focoLinha;
  if (focoLinha >= atual + vis) atual = focoLinha - vis + 1;
  if (atual > total - vis) atual = total - vis;
  return atual < 0 ? 0 : atual;
}

void faixas_desenhar(Uint32 agora) {
  (void)agora;
  if (anim < .01f) return;
  float a = anim, h, y, contentX = FX_X + 32, contentW = FX_W - 64;
  int ativoGrupo, nAudio = video_n_audio();
  montarGrupos();
  ativoGrupo = grupoDaFaixa(legendaAtiva());
  if (focoIdioma >= nGrupos) focoIdioma = nGrupos - 1;
  if (modo) h = paginaEstilo || focoIdioma > 0 ? 850 : 152 + nGrupos*FX_LINHA;
  else h = paginaMix ? 340 : 260 + (nAudio > 2 ? (nAudio-2)*FX_LINHA : 0);
  if (h > (modo ? 850 : 720)) h = modo ? 850 : 720;
  y = 1024 - h;
  gfx_cor((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,0,0,0,.58f*a);
  gfx_cor((GfxRect){FX_X,y,FX_W,h},.06f,.02f,.02f,.02f,.96f*a);
  const char *titulo = modo ? paginaEstilo ? i18n("ESTILO DA LEGENDA") : i18n("LEGENDAS")
                           : paginaMix ? i18n("MIXAGEM") : i18n("ÁUDIO");
  const char *acao = modo ? paginaEstilo ? i18n("Legendas") : i18n("Ajustes")
                         : paginaMix ? i18n("Áudio") : i18n("Ajustes");
  txt_desenhar_alpha(txt_linha(TXT_PG_ROTULO,titulo,172,172,172,255),
                    contentX+20,y+42,a);
  GfxRect bot = { FX_X+FX_W-210, y+27, 174, 52 };
  gfx_cor(bot,.3f, focoCabecalho ? .30f : .12f,
          focoCabecalho ? .30f : .12f, focoCabecalho ? .30f : .12f,
          focoCabecalho ? a : .70f*a);
  if (focoCabecalho) {
    float fr,fg,fb; corFocoFaixa(&fr,&fg,&fb);
    gfx_cor(bot,.3f,fr,fg,fb,a);
    gfx_anel(bot,.3f,2,fr,fg,fb,a);
  } else gfx_anel(bot,.3f,2,.7f,.7f,.7f,.28f*a);
  TxtLinha bt = txt_linha(TXT_PG_ROTULO,acao,
                          focoCabecalho?ajustes_tinta_foco():242,
                          focoCabecalho?ajustes_tinta_foco():242,
                          focoCabecalho?ajustes_tinta_foco():242,255);
  txt_desenhar_alpha(bt,bot.x+(bot.w-bt.w)*.5f,bot.y+(bot.h-bt.h)*.5f,a);
  gfx_cor((GfxRect){contentX+8,y+96,contentW-16,1},0,1,1,1,.18f*a);
  float inicio = y+116, fim = y+h-28;
  if (paginaMix) {
    linhaPainel(contentX,inicio,contentW,i18n("Amplificação de áudio"),
                i18n("Indisponível neste dispositivo"),0,0,1,a);
    linhaPainel(contentX,inicio+FX_LINHA,contentW,
                i18n("Salvar amplificação: Desligado"),
                i18n("A mixagem não está disponível no player nativo"),0,0,1,a);
    return;
  }
  if (paginaEstilo) {
    int vis = (int)((fim-inicio)/FX_LINHA);
    if (vis < 1) vis = 1;
    visiveis = vis; coluna = FX_COL_ESTILO; ajustarRolagem();
    gfx_recorte(contentX,inicio,contentW,fim-inicio);
    for (int i = rolagem[FX_COL_ESTILO]; i < FX_N_ESTILO && i < rolagem[FX_COL_ESTILO]+vis; i++) {
      linhaEstilo(contentX,inicio+(i-rolagem[FX_COL_ESTILO])*FX_LINHA,
                  contentW,i,!focoCabecalho && foco[FX_COL_ESTILO]==i,a);
    }
    gfx_sem_recorte();
    if (syncFala) {
      GfxRect caixa = { 340, 165, 1240, 750 };
      gfx_cor((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,0,0,0,.82f*a);
      gfx_cor(caixa,.04f,.055f,.055f,.065f,a);
      txt_desenhar_alpha(txt_linha(TXT_TITULO3,i18n("Sincronizar por fala"),255,255,255,255),
                        caixa.x+56,caixa.y+42,a);
      if (!syncCapturado) {
        const char *aviso = syncAviso
          ? i18n("Sem falas disponíveis. Escolha uma legenda renderizada pelo app.")
          : i18n("Aperte OK no início da fala e escolha-a. Repita mais adiante para corrigir a deriva.");
        txt_bloco(TXT_BODY,aviso,205,205,210,caixa.x+56,caixa.y+180,
                  caixa.w-112,42,a,3);
      } else {
        txt_desenhar_alpha(txt_linha(TXT_BODY,i18n("Selecione a fala que você ouviu:"),205,205,210,255),
                          caixa.x+56,caixa.y+122,a);
        char contador[48];
        snprintf(contador,sizeof contador,"%d / %d",syncInicio+syncFoco+1,syncTotal);
        TxtLinha cont = txt_linha(TXT_PG_ROTULO,contador,180,180,185,255);
        txt_desenhar_alpha(cont,caixa.x+caixa.w-56-cont.w,caixa.y+122,a);
        for (int i = 0; i < syncN; i++) {
          GfxRect linha = {caixa.x+48,caixa.y+192+i*69,caixa.w-96,62};
          if (i == syncFoco) {
            float fr,fg,fb; corFocoFaixa(&fr,&fg,&fb);
            gfx_cor(linha,.08f,fr,fg,fb,a);
          }
          char rot[890];
          int min = (int)syncCues[i].inicio / 60;
          double seg = syncCues[i].inicio - min*60;
          snprintf(rot,sizeof rot,"%02d:%05.2f  %s",min,seg,syncCues[i].texto);
          for (char *p = rot; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
          txt_desenhar_alpha(txt_linha_corta(TXT_BODY,rot,235,235,240,255,linha.w-32),
                            linha.x+16,linha.y+10,a);
        }
      }
      txt_desenhar_alpha(txt_linha(TXT_PG_FIM,
                        syncAviso == 3
                          ? i18n("Falas incompatíveis ou ajuste inicial acima de 3 min. Tente outra fala.")
                          : i18n("↑↓ falas · ←→ pular 7 · OK confirmar · Voltar cancelar"),
                        syncAviso == 3 ? 230 : 165,
                        syncAviso == 3 ? 170 : 165,
                        syncAviso == 3 ? 120 : 170,255),
                        caixa.x+56,caixa.y+caixa.h-52,a);
    }
    return;
  }
  if (!modo) {
    int vis = (int)((fim-inicio)/FX_LINHA);
    if (vis < 1) vis = 1;
    visiveis = vis; coluna = 0; ajustarRolagem();
    gfx_recorte(contentX,inicio,contentW,fim-inicio);
    for (int i = rolagem[0]; i < nAudio && i < rolagem[0]+vis; i++) {
      const VideoFaixa *f = video_audio(i);
      linhaPainel(contentX,inicio+(i-rolagem[0])*FX_LINHA,contentW,
                   f ? f->rotulo : "",f ? i18n(ling_nome(f->idioma)) : "",
                   !focoCabecalho && foco[0]==i,i==video_audio_atual(),0,a);
    }
    gfx_sem_recorte();
    if (!nAudio)
      txt_bloco(TXT_PG_FIM,i18n("Nenhuma faixa de áudio disponível nesta fonte."),
                180,180,180,contentX+20,inicio+22,contentW-40,28,a,2);
    return;
  }
  int linguaVis = (int)((focoIdioma > 0 ? 300.f : fim-inicio)/FX_LINHA);
  if (linguaVis < 1) linguaVis = 1;
  if (linguaVis > nGrupos) linguaVis = nGrupos;
  rolagemIdioma = rolarPara(focoIdioma,nGrupos,linguaVis,rolagemIdioma);
  float linguaH = linguaVis*FX_LINHA;
  gfx_recorte(contentX,inicio,contentW,linguaH);
  for (int g = rolagemIdioma; g < nGrupos && g < rolagemIdioma+linguaVis; g++) {
    char sub[64];
    if (g) snprintf(sub,sizeof sub,i18n("%d faixa(s)"),grupos[g].total);
    else sub[0]=0;
    linhaPainel(contentX,inicio+(g-rolagemIdioma)*FX_LINHA,contentW,
                grupos[g].nome,sub,!focoCabecalho && !focoOpcoes && focoIdioma==g,
                g==ativoGrupo,0,a);
  }
  gfx_sem_recorte();
  if (focoIdioma <= 0) return;
  float optsY = inicio+linguaH+28;
  gfx_cor((GfxRect){contentX+8,optsY-14,contentW-16,1},0,1,1,1,.14f*a);
  int optsVis = (int)((fim-optsY)/FX_LINHA);
  if (optsVis < 1) optsVis = 1;
  if (focoOpcao >= grupos[focoIdioma].total) focoOpcao = grupos[focoIdioma].total-1;
  if (focoOpcao < 0) focoOpcao = 0;
  rolagemOpcao = rolarPara(focoOpcao,grupos[focoIdioma].total,optsVis,rolagemOpcao);
  gfx_recorte(contentX,optsY,contentW,fim-optsY);
  for (int o=rolagemOpcao; o<grupos[focoIdioma].total && o<rolagemOpcao+optsVis; o++) {
    int i = faixaDaOpcao(focoIdioma,o);
    const char *marca = NULL, *rot = rotuloLegenda(i,&marca);
    if (!marca) marca = i < video_n_legenda() ? i18n("Incorporada") : "OpenSubtitles";
    linhaPainel(contentX,optsY+(o-rolagemOpcao)*FX_LINHA,contentW,
                rot,marca,!focoCabecalho && focoOpcoes && focoOpcao==o,
                i==legendaAtiva(),0,a);
  }
  gfx_sem_recorte();
}
