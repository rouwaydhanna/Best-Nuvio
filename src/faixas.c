#include "autosync.h"
#include "legpref.h"
#include "legmemo.h"
#include "dados.h"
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
#include "subtitle_engine.h"
#include "assrender.h"
#include "ajustes.h"
#include "catalogo.h"
#include "streams.h"
#include "subtitle_match.h"
#include "subtitle_catalog.h"
#include "linguas.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

// O painel webOS do Enhanced mede 640px e fica a 64px da borda direita.
#define FX_LINHA   76.0f
#define FX_OPCAO   104.0f
#define FX_X       1216.0f
#define FX_W       640.0f
#define FX_MAX_GRUPOS (LEG_MAX + 2)

static int aberta, coluna, foco[3];
// Rolagem do audio e do estilo; idiomas e opcoes de legenda tem janelas proprias.
static int rolagem[3];
// Quantas linhas cabem no painel. Calculada no desenho (depende da altura
// escolhida ali) e lida pelo tratamento de tecla, que roda antes.
static int visiveis = 8;
// Autosync: run pending for the addon subtitle just chosen; run asked by hand.
static int autoPendente, autoPedidoManual;
// SUBTITLE TIMING (subtitle sync): key of the subtitle on screen in legmemo.c
// ("" = nothing to remember), whether the subtitle on screen was picked by the
// app (then autosync may swap it for a better one of the same language), and
// the quick timing card (CH +/-).
static char syncChave[LEGMEMO_CHAVE];
static int legEscolhaAuto, dicaSyncMostrada, syncSujo, embutidaConferida;
// FOLLOW-UP CHECKS: after autosync lined the subtitle up against the embedded
// track, the film is checked again further on (a cut or an ad break the
// subtitle lacks shows up only later). conferirAte = media time compared so far.
static int conferir;
static double conferirAte;
static AutosyncRef conferirRef;
static Uint32 syncMudouEm;
static int tempoAberto;
static Uint32 tempoAte;
static float tempoAnim;
static void guardarSync(int origem);
static void restaurarSync(int i);
static int iniciarAutosync(int manual);
static void abrirTempo(int comPrazo);
static void ajustarRolagem(void);
static float anim;
static int paginaEstilo, paginaMix, focoCabecalho, focoIdioma, focoOpcao, focoOpcoes;
static int rolagemIdioma, rolagemOpcao;
static int estiloLado = -1;
// 1.6 sheet: focus is on the Audio column (else languages/options, see focoOpcoes).
static int naAudio;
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

// Qual legenda EXTERNA (OpenSubtitles) esta valendo, em indice da lista
// combinada — ou -1 quando a ativa e embutida ou nao ha nenhuma.
//
// Isto vive aqui e nao no video.c porque o pipeline nao devolve essa
// informacao: video_legenda_externa manda o setSubtitleSource com a URL e o
// legAtual do video.c fica intocado, apontando para a legenda EMBUTIDA de
// antes. Sem esta variavel, escolher uma legenda do OpenSubtitles fazia a
// marca de "ativa" ficar em outra linha (ou em "Desativada") e a folha
// reabria com o foco no lugar errado — a legenda certa tocava, so a folha
// mentia sobre qual era.
static int legExterna = -1;
static char legExternaUrl[4096],legExternaProvider[64];

static int legAuto;
static Uint32 legAutoDesde;
static int ehPgs(const VideoFaixa *f) { return f && !strcmp(f->codec,"S_HDMV/PGS"); }
static int ehAss(const VideoFaixa *f) { return f && (!strcmp(f->codec,"S_TEXT/ASS") || !strcmp(f->codec,"S_TEXT/SSA")); }
int faixas_legenda_embutida_na_tv(void) {
#if (defined(__arm__) && !defined(__ANDROID__)) || defined(__EMSCRIPTEN__)
  return subtitle_engine_native();
#else
  return 0; /* Mac/Media3 deliver cues to the app, not to a native video plane. */
#endif
}
void faixas_reiniciar(void) {
  if (syncSujo) guardarSync(LEGMEMO_MANUAL);
  autosync_cancelar();
  syncChave[0]=0;legEscolhaAuto=syncSujo=tempoAberto=embutidaConferida=0;
  legExterna=-1;legExternaUrl[0]=0;autoPendente=autoPedidoManual=0;conferir=0;aberta=syncFala=0;legAuto=1;legAutoDesde=0;
  subtitle_engine_reset();
}
static int legendaAtiva(void) {
  if(legExternaUrl[0]) {
    for(int i=0;i<addons_n_legendas();i++) {
      const Legenda *l=addons_legenda(i);
      if(l && !strcmp(l->url,legExternaUrl) && !strcmp(l->provedor,legExternaProvider))return video_n_legenda()+i;
    }
    return -1; // pending lookup must not mark an unrelated option as active
  }
  if(legExterna>=0)return legExterna;
  int selected=subtitle_engine_selected();
  return selected>=0?selected:video_legenda_atual();
}

// Paineis separados: 0 = Audio, 1 = Legendas. Cada um tem cabecalho e paginas.
static int modo;
// O painel de legenda tem idiomas e faixas empilhados; Estilo e outra pagina.
#define FX_COL_ESTILO 2
#define FX_N_ESTILO   12
#define FX_EST_FONTE  8
#define FX_EST_SYNC   9
#define FX_EST_AUTO   10

typedef struct { char codigo[32]; char nome[72]; int total; } FxGrupo;
static FxGrupo grupos[FX_MAX_GRUPOS];
static int nGrupos, ordemLeg[LEG_MAX], ordemN;
static unsigned ordemVersao=(unsigned)-1;
static int compararOpcao(const void *a,const void *b) {
  int x=*(const int *)a,y=*(const int *)b;
  const Legenda *l=addons_legenda(x),*r=addons_legenda(y);
  int n=l && r?subtitle_option_compare(l,r):0;
  return n?n:x-y;
}
static int evidenciaLegenda(int indice) {
  const Stream *s = stream_item(stream_atual());
  const Legenda *l = addons_legenda(indice);
  const char *fonte;
  double fps;
  int arquivoCasa, lancamentoCasa;
  if (!s || !l) return 0;
  fonte = s->arquivo[0] ? s->arquivo :
          s->titulo[0] && (strstr(s->titulo, ".mkv") || strstr(s->titulo, ".mp4"))
            ? s->titulo :
          (strstr(s->url, ".mkv") || strstr(s->url, ".mp4")) ? s->url : NULL;
  if (!fonte) return 0;
  fps = video_fps_atual();
  arquivoCasa = subtitle_release_match(fonte, l->arquivo, fps, l->fps, 1);
  lancamentoCasa = subtitle_release_match(fonte, l->lancamento, fps, l->fps, 1);
  if (!arquivoCasa && !lancamentoCasa) return 0;
  return (arquivoCasa ? 2 : 1) + (fps > 0 && l->fps > 0 ? 2 : 0);
}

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
  unsigned versao=addons_legendas_versao();
  int total=addons_n_legendas();if(total>LEG_MAX)total=LEG_MAX;
  if(versao!=ordemVersao || total!=ordemN) {
    ordemVersao=versao;ordemN=total;
    for(int i=0;i<total;i++)ordemLeg[i]=i;
    qsort(ordemLeg,(size_t)total,sizeof ordemLeg[0],compararOpcao);
  }
  char focoAnterior[32] = "";
  if (focoIdioma >= 0 && focoIdioma < nGrupos)
    snprintf(focoAnterior, sizeof focoAnterior, "%s", grupos[focoIdioma].codigo);
  nGrupos = 1;
  memset(grupos, 0, sizeof grupos);
  snprintf(grupos[0].nome, sizeof grupos[0].nome, "%s", i18n("Nenhuma"));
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
    // O filtro de favoritos limita as buscas externas. A faixa selecionada
    // permanece visivel para que a folha nunca pareca ter perdido a selecao.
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
  // Desativada, Embutidas, idiomas preferidos e depois os demais em ordem
  // alfabetica. Desconhecido fica no fim.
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

/* Uma unica legenda por idioma recebe o badge. Match pelo arquivo vale mais
 * que release alternativo; FPS declarado desempata. Empate preserva a ordem. */
static int melhorLegendaGrupo(int grupo) {
  int melhor = -1, evidencia = 0;
  for (int j = 0; j < addons_n_legendas(); j++) {
    int i = video_n_legenda() + j;
    int atual;
    if (grupoDaFaixa(i) != grupo) continue;
    atual = evidenciaLegenda(j);
    if (atual > evidencia) { melhor = i; evidencia = atual; }
  }
  return melhor;
}

static int faixaDaOpcao(int grupo, int opcao) {
  if (grupo <= 0 || grupo >= nGrupos) return -1;
  if (video_n_legenda() > 0 && grupo == 1)
    return opcao >= 0 && opcao < video_n_legenda() ? opcao : -1;
  for (int j = 0; j < ordemN; j++) {
    int i = video_n_legenda() + ordemLeg[j];
    if (grupoDaFaixa(i) != grupo) continue;
    if (opcao-- == 0) return i;
  }
  return -1;
}

static int nLinhas(int col);

void faixas_abrir(void) { faixas_abrir_em(0); }

// Abre o painel pedido pelo icone do player, na pagina de faixas.
void faixas_abrir_em(int col) {
  int n;
  aberta = 1;
  modo = (col == 1) ? 1 : 0;
  coluna = modo;                 // audio -> col 0; legenda -> col 1
  naAudio = !modo;
  paginaEstilo = paginaMix = 0;
  syncFala = 0;
  estiloLado = -1;
  focoCabecalho = 0;
  rolagemIdioma = rolagemOpcao = 0;
  montarGrupos();
  focoIdioma = grupoDaFaixa(legendaAtiva());
  focoOpcoes = focoIdioma > 0;
  focoOpcao = 0;
  for (int i = 0; i < grupos[focoIdioma].total; i++)
    if (faixaDaOpcao(focoIdioma, i) == legendaAtiva()) { focoOpcao = i; break; }
  foco[0] = video_audio_atual();
  // A legenda pode estar desligada (-1); a primeira linha da coluna e sempre
  // "Desativada", entao o indice da lista e deslocado em um.
  foco[1] = legendaAtiva() + 1;
  // A folha pode abrir enquanto o video e varias buscas ainda disputam RAM.
  // A sonda do MKV continua no primeiro uso de uma faixa embutida (aplicar),
  // quando codec/ordinal sao de fato necessarios para reproduzi-la.
  if (modo) txt_podar_inativas(120);
  // Clamp nas duas colunas. A lista de legendas CRESCE durante a sessao (as do
  // OpenSubtitles chegam depois) e a de audio so existe apos o sourceInfo:
  // guardar um indice de antes e reabrir sem conferir poe o foco fora do vetor.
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
  if (col == 0) { int n = video_n_audio(); return n + 1; }   // +1: playback speed
  return nLegendas() + 1;   // +1 pela linha "Desativada"
}

// --- COLUNA DE ESTILO --------------------------------------------------------
//
// Oito linhas "rotulo: valor". OK cicla o valor e aplica NA HORA. A ultima
// linha restaura o conjunto inteiro sem exigir dezenas de toques no controle.
static const char *const EST_ROT[FX_N_ESTILO] = {
  "Tamanho", "Negrito", "Cor", "Opacidade", "Fundo", "Posição", "Contorno", "Atraso",
  "Fonte da legenda", "Sincronizar por fala", "Sincronizar automaticamente", "Restaurar padrão"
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
    case FX_EST_FONTE:
      snprintf(dst, tam, "%s", TXT_FAMILIAS_PT[e->fonte >= 0 && e->fonte < TXT_FAMILIA_N
                                                ? e->fonte : TXT_FAMILIA_NETFLIX]);
      break;
    case FX_EST_SYNC: snprintf(dst, tam, "%s", i18n("Abrir")); break;
    case FX_EST_AUTO:
      snprintf(dst, tam, "%s", i18n(autosync_trabalhando() ? "Sincronizando…"
                                    : "Compara com uma legenda de referência"));
      break;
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
    // A cor escolhida vale para legendas simples e para as falas ASS.
    case 2: e->cor     = voltaIndice(e->cor,dir,VIDEO_LEG_NCORES); player_leg_estilo_tocou(PLR_LEG_COR); break;
    case 3: e->opacidade = voltaIndice(e->opacidade,dir,4); break;
    case 4: e->fundo   = voltaIndice(e->fundo,dir,5); break;
    case 5:
      e->posicao += dir * 5;
      if (e->posicao < -20) e->posicao = -20;
      if (e->posicao > 50) e->posicao = 50;
      break;
    case 6: e->borda   = e->borda ? 0 : 2; break;
    // O alcance e o passo seguem o Enhanced. Na borda mantemos o valor, sem
    // saltar de +180 s para -180 s ao pressionar mais uma vez.
    case 7:
      e->atrasoMs += dir * 100;
      if (e->atrasoMs > 180000) e->atrasoMs = 180000;
      if (e->atrasoMs < -180000) e->atrasoMs = -180000;
      syncSujo = 1; syncMudouEm = SDL_GetTicks();
      break;
    case FX_EST_FONTE: {
      // Subtitle-font order: Netflix Sans first (the default), then the others.
      static const int ORDEM[TXT_FAMILIA_N] = {
        TXT_FAMILIA_NETFLIX, TXT_FAMILIA_INTER, TXT_FAMILIA_DMSANS, TXT_FAMILIA_OPENSANS,
        TXT_FAMILIA_ROBOTO_COND, TXT_FAMILIA_LG, TXT_FAMILIA_DROID };
      int pos = 0;
      for (int k = 0; k < TXT_FAMILIA_N; k++) if (ORDEM[k] == e->fonte) pos = k;
      e->fonte = ORDEM[voltaIndice(pos, dir ? dir : 1, TXT_FAMILIA_N)];
      break; }
    case FX_EST_SYNC: return;
    case FX_EST_AUTO: return;
    default:
      *e = (VideoLegendaEstilo){ 100, 0, 0, 5, 2, 0, 0, 0, TXT_FAMILIA_NETFLIX };
      // Restaurar o estilo padrao do app.
      player_leg_estilo_tocou(PLR_LEG_NADA);
      break;
  }
  player_leg_estilo_mudou();
}

// Rotulo da linha `i` da coluna de legenda. Ate video_n_legenda() sao as
// embutidas; depois vem as do OpenSubtitles.
static const char *rotuloLegenda(int i,const char **marca) {
  int embedded=video_n_legenda();
  if(i<embedded) {
    const VideoFaixa *f=video_legenda(i);
    *marca=subtitle_engine_selected()==i && subtitle_engine_loading()?i18n("Incorporada · carregando"):
      ehPgs(f)?i18n("Incorporada · PGS"):ehAss(f)?i18n("Incorporada · ASS"):i18n("Incorporada");
    // The TV is drawing this track (the app could not extract it): say so and
    // why, since then only some subtitle settings reach it.
    // A PGS track has no TV fallback: when its window failed, say why.
    if(subtitle_engine_selected()==i && subtitle_engine_image() && subtitle_engine_motivo()[0]) {
      static char m[128];
      snprintf(m,sizeof m,i18n("Incorporada · PGS · falhou (%s)"),subtitle_engine_motivo());
      *marca=m;
    }
    if(subtitle_engine_selected()==i && subtitle_engine_native() && subtitle_engine_motivo()[0]) {
      static char m[128];
      snprintf(m,sizeof m,i18n("Incorporada · desenhada pela TV (%s)"),subtitle_engine_motivo());
      *marca=m;
    }
    return f?f->rotulo:"";
  }
  const Legenda *l=addons_legenda(i-embedded);*marca=l&&l->provedor[0]?l->provedor:i18n("Legenda");return l?i18n(l->rotulo):"";
}
static void escolherLegenda(int i) {
  if (syncSujo) guardarSync(LEGMEMO_MANUAL);
  autosync_cancelar();autoPendente=0;
  player_leg_sincronizacao_limpar();legExterna=-1;legExternaUrl[0]=0;
  if(i>=video_n_legenda()) {
    const Legenda *l=addons_legenda(i-video_n_legenda());
    if(l&&l->url[0]){legExterna=i;autoPendente=1;snprintf(legExternaUrl,sizeof legExternaUrl,"%s",l->url);snprintf(legExternaProvider,sizeof legExternaProvider,"%s",l->provedor);subtitle_engine_select_headers(-1,l->url,l->cabecalhos);}
  } else subtitle_engine_select(i,NULL);
  restaurarSync(i);
}

// PLAYBACK SPEED: the last row of the Audio page. Left/right step through the
// list; OK moves to the next speed and wraps around.
static const double FX_VELOCIDADES[] = { 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0 };
#define FX_N_VELOCIDADES ((int)(sizeof FX_VELOCIDADES / sizeof *FX_VELOCIDADES))
static int indiceVelocidade(void) {
  double v = video_velocidade_atual();
  int melhor = 2;
  for (int i = 0; i < FX_N_VELOCIDADES; i++)
    if (fabs(FX_VELOCIDADES[i] - v) < fabs(FX_VELOCIDADES[melhor] - v)) melhor = i;
  return melhor;
}
static void mudarVelocidade(int passo, int circular) {
  int i = indiceVelocidade() + passo;
  if (circular) i = (i + FX_N_VELOCIDADES) % FX_N_VELOCIDADES;
  if (i < 0) i = 0;
  if (i >= FX_N_VELOCIDADES) i = FX_N_VELOCIDADES - 1;
  video_velocidade(FX_VELOCIDADES[i]);
}
// Remembers the language the viewer picked on this title (legpref.c).
static void lembrarEscolha(int i) {
  const CatItem *ci = cat_item(player_indice());
  const char *idioma = NULL;
  if (!ci || !ci->imdb[0] || player_id_canal()[0]) return;
  if (i < 0) idioma = "none";
  else if (i < video_n_legenda()) { const VideoFaixa *f = video_legenda(i); idioma = f ? f->idioma : NULL; }
  else { const Legenda *l = addons_legenda(i - video_n_legenda()); idioma = l ? l->idioma : NULL; }
  if (idioma && idioma[0]) legpref_guardar(ci->imdb, idioma);
}

static void aplicar(void) {
  if (coluna == 0) {
    if (foco[0] == video_n_audio()) { mudarVelocidade(1, 1); return; }
    if (video_n_audio() > 0) video_escolher_audio(foco[0]);
  } else {
    // A pessoa escolheu: a automatica nao mexe mais nesta sessao, nem se a
    // escolha foi "Desativada".
    legAuto = 0;
    legEscolhaAuto = 0;
    escolherLegenda(foco[1] - 1);
    lembrarEscolha(foco[1] - 1);
  }
}

// LEGENDA AUTOMATICA (#129). Roda a cada quadro enquanto `legAuto` esta de pe,
// e so decide quando da para decidir bem (ling_legenda_auto). Os prazos existem
// porque as duas listas podem nunca "fechar": a sonda do MKV so dispara com
// buffer saudavel, e numa fonte lenta isso demora; o fio de legendas consulta
// cada addon com 25 s de teto. Vencido o prazo, decide-se com o que ha.
#define FX_AUTO_EMB_MS  30000u   // espera pelos idiomas das embutidas
#define FX_AUTO_FIM_MS  60000u   // desiste de vez: legenda ligada no minuto 5 assusta
// Language of embedded track i for the automatic pick. Many files leave the
// tag empty ("und"); the track name often says it ("English", "English SDH").
static const char *idiomaEmbutida(int i) {
  static char cod[NV_FAIXA_MAX][16];
  const VideoFaixa *f = video_legenda(i);
  if (!f || i < 0 || i >= NV_FAIXA_MAX) return "";
  if (f->idioma[0] && strcasecmp(f->idioma, "und") && strcmp(f->idioma, "(null)")) return f->idioma;
  subtitle_language(f->rotulo, NULL, cod[i], sizeof cod[i]);
  return strcmp(cod[i], "und") ? cod[i] : "";
}

// EMBEDDED WINS (Roro prefers them): when the app turned on an addon subtitle
// because the file's languages were not known yet, and an embedded track of
// the same language shows up later, switch to it once.
static void preferirEmbutida(void) {
  const CatItem *ci;
  const char *pref;
  if (embutidaConferida || legAuto || !legEscolhaAuto || legExterna < 0 || aberta) return;
  if (!video_mkv_sondado() || !video_n_legenda()) return;
  embutidaConferida = 1;
  ci = cat_item(player_indice());
  pref = ci && ci->imdb[0] ? legpref_do_titulo(ci->imdb) : NULL;
  if (!pref) pref = ling_legenda();
  if (!pref || !*pref || !strcasecmp(pref, "none")) return;
  for (int i = 0; i < video_n_legenda() && i < NV_FAIXA_MAX; i++) {
    const char *l = idiomaEmbutida(i);
    if (l[0] && ling_legenda_visivel(l) && ling_casa(l, pref)) {
      printf("[legenda] automatica: trocando a de addon pela embutida %d (%s)\n", i, l);
      fflush(stdout);
      legEscolhaAuto = 0;
      escolherLegenda(i);
      return;
    }
  }
}

static void legendaAutomatica(Uint32 agora) {
  const char *emb[NV_FAIXA_MAX], *add[LEG_MAX];
  const CatItem *ci;
  int nEmb, nAdd = 0, embFechado, addFechado = 1, i, r;
  Uint32 passou;
  if (!legAuto || aberta || !player_aberto() || !player_com_video()) return;
  // Canal ao vivo nao tem legenda de addon nem idioma no arquivo que valha.
  if (player_id_canal()[0]) { legAuto = 0; return; }
  // A lista de faixas so existe depois do sourceInfo (LG) / lerFaixas (Tizen).
  // Antes dele a sonda "ja voltou" por falta de pendencia (ver
  // video_mkv_sondado) e as embutidas pareceriam fechadas e vazias.
  if (!legAutoDesde) legAutoDesde = agora | 1u;
  passou = agora - legAutoDesde;
  if (!video_n_audio() && !video_n_legenda() && passou < 8000u) return;
  nEmb = video_n_legenda();
  if (nEmb > NV_FAIXA_MAX) nEmb = NV_FAIXA_MAX;
  for (i = 0; i < nEmb; i++) emb[i] = idiomaEmbutida(i);
  embFechado = video_mkv_sondado() != 0 || passou >= FX_AUTO_EMB_MS;
  // So confia na lista dos addons quando ela e DESTE titulo: sem imdb o app
  // nao pede legenda nenhuma (app.c), e o que estiver em memoria e do anterior.
  ci = cat_item(player_indice());
  if (ci && ci->imdb[0]) {
    nAdd = addons_n_legendas();
    if (nAdd > LEG_MAX) nAdd = LEG_MAX;
    for (i = 0; i < nAdd; i++) { const Legenda *l = addons_legenda(i); add[i] = l ? l->idioma : ""; }
    addFechado = addons_legendas_prontas();
  }
  if (passou >= FX_AUTO_FIM_MS) embFechado = addFechado = 1;
  // A choice the viewer made on THIS title before (legpref.c) wins over the
  // global subtitle language.
  const char *pref = ci && ci->imdb[0] ? legpref_do_titulo(ci->imdb) : NULL;
  if (pref && !strcmp(pref, "none")) {
    legAuto = 0;
    if (subtitle_engine_selected() >= 0 || legExterna >= 0) escolherLegenda(-1);
    return;
  }
  if (!pref) pref = ling_legenda();
  r = ling_legenda_auto(pref, emb, nEmb, embFechado, add, nAdd, addFechado);
  if (r == LING_AUTO_ESPERA) return;
  legAuto = 0;
  if (r == LING_AUTO_NADA) {
    if (ling_legenda()[0] && strcasecmp(ling_legenda(), "none"))
      printf("[legenda] automatica: nada em '%s' (%d embutida(s), %d de addon)\n",
             ling_legenda(), nEmb, nAdd);
    fflush(stdout);
    return;
  }
  // SAME LANGUAGE, BEST MATCH: the language rule takes the first addon line of
  // that language; a subtitle named after this exact release is timed for it,
  // so it goes first.
  if (r >= nEmb) {
    // Copy: ling_grupo_codigo may return a rotating buffer that the calls in
    // the loop overwrite (that made every language "match").
    char g[16];
    int melhor = r, ev = evidenciaLegenda(r - nEmb);
    snprintf(g, sizeof g, "%s", ling_grupo_codigo(add[r - nEmb]));
    for (i = 0; i < nAdd; i++) {
      int e;
      if (!add[i] || strcasecmp(ling_grupo_codigo(add[i]), g)) continue;
      e = evidenciaLegenda(i);
      if (e > ev) { ev = e; melhor = nEmb + i; }
    }
    r = melhor;
  }
  if (r == subtitle_engine_selected() || (r>=nEmb && r==legExterna)) return;
  printf("[legenda] automatica: '%s' -> %s %d (%s) aos %u ms\n", ling_legenda(),
         r < nEmb ? "embutida" : "addon", r < nEmb ? r : r - nEmb,
         r < nEmb ? emb[r] : add[r - nEmb], (unsigned)passou);
  fflush(stdout);
  escolherLegenda(r);
  legEscolhaAuto = r >= nEmb;
}

void faixas_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberta || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (syncFala) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
      syncFala = 0;
    } else if (!syncCapturado && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
      // Captura no mesmo relogio que desenha a legenda. posSeg sozinho e a
      // ultima amostra do pipeline e pode atrasar ate uma atualizacao inteira.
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
        // Delay is a single offset on the media clock; compensate for remote reaction time.
        int ajuste;
        ajuste = player_leg_sincronizar_fala(syncTempo, syncCues[syncFoco].inicio);
        if (!ajuste) { syncAviso = 3; return; }
        player_toast(i18n("Atraso da legenda ajustado"),4500);
        guardarSync(LEGMEMO_MANUAL);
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
      focoCabecalho = 0;
      coluna = naAudio ? 0 : 1;
    } else aberta = 0;
    return;
  }
  if (focoCabecalho) {
    // 1.6 sheet header: the timing button (2) sits left of settings (1).
    if (!paginaEstilo && k == SDLK_LEFT) { focoCabecalho = 2; return; }
    if (!paginaEstilo && k == SDLK_RIGHT) { focoCabecalho = 1; return; }
    if (focoCabecalho == 2 && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
      focoCabecalho = 0;
      if (legendaAtiva() < 0) { player_toast(i18n("Ligue uma legenda para ajustar a sincronia."), 3000); return; }
      aberta = 0;
      abrirTempo(0);
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // The settings button of the 1.6 sheet: subtitle style, sync and font.
      if (!paginaEstilo) { modo = 1; paginaEstilo = 1; coluna = FX_COL_ESTILO; estiloLado = -1; }
      else { paginaEstilo = 0; coluna = naAudio ? 0 : 1; }
      focoCabecalho = 0;
      return;
    }
    if (k == SDLK_DOWN) focoCabecalho = 0;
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
      if (foco[FX_COL_ESTILO] == 7 || foco[FX_COL_ESTILO] == FX_EST_FONTE)
        ajustarEstilo(foco[FX_COL_ESTILO], -1);
    }
    else if (k == SDLK_RIGHT) {
      estiloLado = 1;
      if (foco[FX_COL_ESTILO] == 7 || foco[FX_COL_ESTILO] == FX_EST_FONTE)
        ajustarEstilo(foco[FX_COL_ESTILO], 1);
    }
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (foco[FX_COL_ESTILO] == FX_EST_AUTO) {
        if (legExterna < 0) player_toast(i18n("Escolha primeiro uma legenda de addon."), 4000);
        else if (!autosync_trabalhando()) {
          int r = iniciarAutosync(1);
          if (!r) player_toast(i18n("Não há uma legenda de referência para comparar. Use CH + / CH − para ajustar."), 6000);
          else if (r > 0) autoPedidoManual = 1;
        }
      } else if (foco[FX_COL_ESTILO] == FX_EST_SYNC) {
        syncFala = 1; syncCapturado = syncN = syncAviso = 0;
        syncDeslocamento = syncInicio = syncTotal = 0;
      } else ajustarEstilo(foco[FX_COL_ESTILO],estiloLado);
    }
    ajustarRolagem();
    return;
  }
  // THE 1.6 SHEET: three columns side by side, Audio | subtitle languages |
  // the subtitles of the focused language. LEFT/RIGHT walk the columns, UP
  // from a first row reaches the settings button at the top right.
  {
    int nA = video_n_audio();
    int temOpcoes = focoIdioma > 0 && grupos[focoIdioma].total > 0;
    if (k == SDLK_LEFT) {
      if (focoOpcoes) focoOpcoes = 0;
      else naAudio = 1;
    } else if (k == SDLK_RIGHT) {
      if (naAudio) naAudio = 0;
      else if (temOpcoes) focoOpcoes = 1;
    } else if (k == SDLK_UP) {
      if (naAudio) { if (foco[0] > 0) foco[0]--; else focoCabecalho = 1; }
      else if (focoOpcoes) { if (focoOpcao > 0) focoOpcao--; else focoCabecalho = 1; }
      else if (focoIdioma > 0) { focoIdioma--; focoOpcao = rolagemOpcao = 0; }
      else focoCabecalho = 1;
    } else if (k == SDLK_DOWN) {
      if (naAudio) { if (foco[0] < nA - 1) foco[0]++; }
      else if (focoOpcoes) { if (focoOpcao < grupos[focoIdioma].total - 1) focoOpcao++; }
      else if (focoIdioma < nGrupos - 1) { focoIdioma++; focoOpcao = rolagemOpcao = 0; }
    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (naAudio) {
        coluna = 0;
        if (nA > 0 && foco[0] < nA) aplicar();
      } else {
        int faixa;
        coluna = 1;
        if (focoOpcoes) faixa = faixaDaOpcao(focoIdioma, focoOpcao);
        else faixa = focoIdioma ? faixaDaOpcao(focoIdioma, 0) : -1;
        if (faixa >= -1 && (faixa >= 0 || !focoIdioma)) {
          foco[1] = faixa + 1;
          aplicar();
          if (!focoOpcoes && faixa >= 0) { focoOpcoes = 1; focoOpcao = 0; }
        }
      }
    }
    coluna = naAudio ? 0 : 1;
  }
}

// --- SUBTITLE TIMING -------------------------------------------------------
// The key of subtitle `i` (combined list index) for legmemo.c: title or
// episode, the subtitle (provider id, else its URL) and the source (exact size,
// else file name), since the same subtitle can be off by a different amount
// on another release.
static void chaveDaFaixa(int i, char *dst, size_t tam) {
  const CatItem *ci = cat_item(player_indice());
  const Stream *st = stream_item(stream_atual());
  char titulo[96], leg[4700], fonte[600];
  int t = 0, e = 0;
  dst[0] = 0;
  if (i < 0 || !ci || !ci->imdb[0] || player_id_canal()[0]) return;
  player_episodio_atual(&t, &e);
  if (t > 0 && e > 0) snprintf(titulo, sizeof titulo, "%s:%d:%d", ci->imdb, t, e);
  else snprintf(titulo, sizeof titulo, "%s", ci->imdb);
  if (i < video_n_legenda()) snprintf(leg, sizeof leg, "emb%d", i);
  else {
    const Legenda *l = addons_legenda(i - video_n_legenda());
    if (!l || !l->url[0]) return;
    snprintf(leg, sizeof leg, "%s:%s", l->provedor, l->id[0] ? l->id : l->url);
  }
  fonte[0] = 0;
  if (st && st->videoSize) snprintf(fonte, sizeof fonte, "%llu", (unsigned long long)st->videoSize);
  else if (st && st->arquivo[0]) snprintf(fonte, sizeof fonte, "%s", st->arquivo);
  else if (st) snprintf(fonte, sizeof fonte, "%s:%s", st->provedor, st->titulo[0] ? st->titulo : st->rotulo);
  legmemo_chave(dst, tam, titulo, leg, fonte);
}

static void guardarSync(int origem) {
  const VideoLegendaEstilo *e = player_leg_estilo();
  syncSujo = 0;
  if (!syncChave[0]) return;
  if (origem == LEGMEMO_MANUAL) conferir = 0;   // the viewer took over
  { double ini[PLAYER_LEG_MAX_PECAS], ex[PLAYER_LEG_MAX_PECAS];
    int np = player_leg_pecas(ini, ex);
    legmemo_guardar_pecas(syncChave, e->atrasoMs, player_leg_escala(), origem, np, ini, ex); }
}

// A subtitle just switched on: the timing that lined it up last time comes
// back, and then autosync has nothing to do.
static void restaurarSync(int i) {
  int ms = 0, origem = 0;
  double escala = 1.0;
  chaveDaFaixa(i, syncChave, sizeof syncChave);
  syncSujo = 0;
  conferir = 0;
  if (!syncChave[0] || !legmemo_buscar(syncChave, &ms, &escala, &origem)) return;
  autoPendente = 0;
  { double ini[LEGMEMO_MAX_PECAS], ex[LEGMEMO_MAX_PECAS];
    int np = legmemo_pecas(syncChave, ini, ex);
    if (!ms && escala == 1.0 && !np) return;
    player_leg_pecas_definir(np, ini, ex); }
  player_leg_estilo()->atrasoMs = ms;
  player_leg_escala_definir(escala);
  player_leg_estilo_mudou();
  { char msg[96];
    snprintf(msg, sizeof msg, i18n("Sincronia da legenda lembrada (%+.1f s)"), ms / 1000.0);
    player_toast(msg, 3500); }
}

static int ordinalTexto(int *numero) {
  *numero = 0;
  for (int i = 0; i < video_n_legenda(); i++) {
    const VideoFaixa *f = video_legenda(i);
    if (f && !strncmp(f->codec, "S_TEXT/", 7)) { *numero = f->numeroMkv; return video_legenda_ordinal_mkv(i); }
  }
  return -1;
}

static void copiarAlvo(AutosyncAlvo *a, int indice, const Legenda *l) {
  a->indice = indice;
  snprintf(a->url, sizeof a->url, "%s", l ? l->url : "");
  snprintf(a->cab, sizeof a->cab, "%s", l ? l->cabecalhos : "");
}

// The embedded text track as a reference (0 when the file has none).
static int refEmbutida(AutosyncRef *r) {
  int numero, ord = ordinalTexto(&numero);
  const char *vu = video_url_atual();
  if (ord < 0 || !vu || !vu[0]) return 0;
  memset(r, 0, sizeof *r);
  r->tipo = AS_REF_EMBUTIDA; r->ordinal = ord; r->numero = numero;
  snprintf(r->cab, sizeof r->cab, "%s", video_cabecalhos_atual());
  snprintf(r->url, sizeof r->url, "%s", vu);
  return 1;
}

// AUTOSYNC (autosync.c). References, best first: the text subtitle embedded in
// the file, then addon subtitles named after this exact release (any
// language). Targets: the subtitle on screen; when the app picked it (not the
// viewer), other subtitles of the same language follow, release matches
// first, so a badly timed pick is swapped for one that fits. Returns 1 when a
// run started, 0 when there is no reference, -1 to try again later.
static int iniciarAutosync(int manual) {
  static AutosyncRef refs[AUTOSYNC_MAX_REF];
  static AutosyncAlvo alvos[AUTOSYNC_MAX_ALVO];
  int nRefs = 0, nAlvos = 0, embutida = 0, atual = legExterna - video_n_legenda();
  int usadas[AUTOSYNC_MAX_REF];
  double pos = player_posicao_legenda_seg();
  const Legenda *la = addons_legenda(atual);
  if (atual < 0 || !la) return 0;
  if (refEmbutida(&refs[0])) {
    // The embedded window is read around the playhead: too early in the
    // film it would hold almost no speech.
    if (pos < 30.0 && !manual) return -1;
    usadas[nRefs++] = -1; embutida = 1;
  }
  // A subtitle named after this release is already timed for it: comparing it
  // with another such subtitle proves nothing.
  if (!evidenciaLegenda(atual)) {
    while (nRefs < 3) {
      int melhor = -1, ev = 0;
      for (int j = 0; j < addons_n_legendas() && j < LEG_MAX; j++) {
        int e, ja = 0;
        if (j == atual) continue;
        for (int k = 0; k < nRefs; k++) if (usadas[k] == j) ja = 1;
        if (ja) continue;
        e = evidenciaLegenda(j);
        if (e > ev) { ev = e; melhor = j; }
      }
      if (melhor < 0) break;
      { const Legenda *l = addons_legenda(melhor);
        refs[nRefs].tipo = AS_REF_ADDON; refs[nRefs].ordinal = -1;
        snprintf(refs[nRefs].url, sizeof refs[nRefs].url, "%s", l->url);
        snprintf(refs[nRefs].cab, sizeof refs[nRefs].cab, "%s", l->cabecalhos); }
      usadas[nRefs++] = melhor;
    }
  }
  if (!nRefs) {
    // CONSENSUS: no subtitle is known to fit this video; the others of the
    // title vote (same language first, then any: speech times do not depend
    // on the language).
    char g[16];
    snprintf(g, sizeof g, "%s", ling_grupo_codigo(la->idioma));
    for (int passada = 0; passada < 2; passada++)
      for (int j = 0; j < addons_n_legendas() && j < LEG_MAX && nRefs < AUTOSYNC_MAX_REF; j++) {
        const Legenda *l = addons_legenda(j);
        int mesma, ja = 0;
        if (j == atual || !l || !l->url[0] || !strcmp(l->url, la->url)) continue;
        mesma = !strcasecmp(ling_grupo_codigo(l->idioma), g);
        if (mesma != (passada == 0)) continue;
        for (int k = 0; k < nRefs; k++) if (!strcmp(refs[k].url, l->url)) ja = 1;
        if (ja) continue;
        memset(&refs[nRefs], 0, sizeof refs[nRefs]);
        refs[nRefs].tipo = AS_REF_CONSENSO; refs[nRefs].ordinal = -1;
        snprintf(refs[nRefs].url, sizeof refs[nRefs].url, "%s", l->url);
        snprintf(refs[nRefs].cab, sizeof refs[nRefs].cab, "%s", l->cabecalhos);
        nRefs++;
      }
    if (nRefs < 2) return 0;
    copiarAlvo(&alvos[nAlvos++], legExterna, NULL);
    printf("[autosync] sem referencia: consenso de %d legenda(s)\n", nRefs);
    fflush(stdout);
    return autosync_iniciar_job(pos, refs, nRefs, alvos, nAlvos) ? 1 : -1;
  }
  copiarAlvo(&alvos[nAlvos++], legExterna, NULL);
  if (legEscolhaAuto && !manual) {
    char g[16];   // copied: see legendaAutomatica
    snprintf(g, sizeof g, "%s", ling_grupo_codigo(la->idioma));
    // Release matches of the language first, then the addon's own order.
    for (int passada = 0; passada < 2; passada++)
      for (int j = 0; j < addons_n_legendas() && j < LEG_MAX && nAlvos < 6; j++) {
        const Legenda *l = addons_legenda(j);
        int ja = j == atual;
        if (!l || !l->url[0] || strcasecmp(ling_grupo_codigo(l->idioma), g)) continue;
        if ((evidenciaLegenda(j) > 0) != (passada == 0)) continue;
        for (int k = 0; k < nRefs; k++) if (usadas[k] == j) ja = 1;
        for (int k = 1; k < nAlvos; k++) if (alvos[k].indice == video_n_legenda() + j) ja = 1;
        if (!ja) copiarAlvo(&alvos[nAlvos++], video_n_legenda() + j, l);
      }
  }
  printf("[autosync] %d referencia(s)%s, %d alvo(s)%s\n", nRefs, embutida ? " (embutida)" : "",
         nAlvos, manual ? ", manual" : "");
  fflush(stdout);
  return autosync_iniciar_job(pos, refs, nRefs, alvos, nAlvos) ? 1 : -1;
}

// The CH +/- hint is shown ONCE on this TV, ever (Roro: seeing it every time
// is annoying); the file remembers it across launches.
static void dicaSync(void) {
  if (dicaSyncMostrada || legExterna < 0) return;
  dicaSyncMostrada = 1;
  { char *ja = dados_ler("legdica.txt");
    if (ja) { free(ja); return; } }
  dados_gravar("legdica.txt", "1\n");
  player_toast(i18n("Legenda fora de sincronia? CH + / CH − ajustam na hora."), 6000);
}

// Applies a full map (base delay, scale, pieces) to the subtitle on screen.
static void aplicarMapa(const AutosyncResultado *r) {
  VideoLegendaEstilo *e = player_leg_estilo();
  e->atrasoMs = r->atrasoMs;
  player_leg_escala_definir(r->escala);
  player_leg_pecas_definir(r->pecas.n, r->pecas.inicio, r->pecas.extra);
  player_leg_estilo_mudou();
}

// Media time of file time t under the player's current map.
static double midiaAtual(double t) {
  AutosyncPecas p;
  memset(&p, 0, sizeof p);
  p.escala = player_leg_escala(); p.atraso = player_leg_estilo()->atrasoMs / 1000.0;
  p.n = player_leg_pecas(p.inicio, p.extra);
  return autosync_pecas_midia(&p, t);
}

static void autoSincronizar(void) {
  AutosyncResultado r;
  double pos = player_posicao_legenda_seg();
  if (autoPendente && legExterna >= 0 && legenda_estado() == LEG_READY &&
      !autosync_trabalhando()) {
    int ini = iniciarAutosync(0);
    if (ini >= 0) autoPendente = 0;
    if (ini == 0 && !evidenciaLegenda(legExterna - video_n_legenda())) dicaSync();
  }
  if (syncSujo) conferir = 0;
  // FOLLOW-UP: 5 minutes past what was compared, check again around the
  // playhead. Lines already compared keep their timing.
  if (conferir && legExterna >= 0 && !autoPendente && !autosync_trabalhando() &&
      legenda_estado() == LEG_READY && pos > conferirAte + 300.0) {
    AutosyncPecas atual;
    memset(&atual, 0, sizeof atual);
    atual.escala = player_leg_escala(); atual.atraso = player_leg_estilo()->atrasoMs / 1000.0;
    atual.n = player_leg_pecas(atual.inicio, atual.extra);
    if (autosync_iniciar_conferencia(pos, &conferirRef, &atual, conferirAte)) {
      printf("[autosync] conferencia aos %.0fs (conferido ate %.0fs)\n", pos, conferirAte);
      fflush(stdout);
      // A failed check must not repeat every frame: count it as done.
      conferirAte = pos;
    }
  }
  // An unsaved hand adjustment is written once the viewer stops pressing.
  if (syncSujo && !tempoAberto && SDL_GetTicks() - syncMudouEm > 2500u) guardarSync(LEGMEMO_MANUAL);
  if (!autosync_resultado(&r)) return;
  if (r.conferencia) {
    // Follow-up check result: only a real change is applied.
    double antes = midiaAtual(player_leg_tempo_arquivo(pos)), depois;
    if (!r.ok || !conferir || legExterna < 0) return;
    if (r.conferidoAte > conferirAte) conferirAte = r.conferidoAte;
    { AutosyncPecas p = r.pecas;
      depois = autosync_pecas_midia(&p, player_leg_tempo_arquivo(pos)); }
    if (fabs(depois - antes) > 0.1 ||
        r.pecas.n != player_leg_pecas(NULL, NULL)) {
      char msg[128];
      aplicarMapa(&r);
      if (fabs(depois - antes) > 0.1) {
        snprintf(msg, sizeof msg, i18n("Legenda reajustada daqui em diante (%+.1f s)"), depois - antes);
        player_toast(msg, 4000);
      }
      guardarSync(LEGMEMO_AUTO);
    }
    return;
  }
  if (r.ok) {
    char msg[160];
    if (r.indice != legExterna && r.indice >= video_n_legenda()) {
      // Another subtitle of the language fits this video: switch to it.
      printf("[autosync] trocando para a legenda %d, que casou\n", r.indice - video_n_legenda());
      fflush(stdout);
      escolherLegenda(r.indice);
      autoPendente = 0;
    }
    if (autoPedidoManual || r.atrasoMs > 100 || r.atrasoMs < -100 || r.escala != 1.0 || r.pecas.n) {
      aplicarMapa(&r);
      if (r.tipoRef == AS_REF_CONSENSO)
        snprintf(msg, sizeof msg, i18n("Legenda sincronizada pelas outras %d legendas (%+.1f s)"),
                 r.votos, r.atrasoMs / 1000.0);
      else if (r.pecas.n)
        snprintf(msg, sizeof msg, i18n("Legenda sincronizada em %d partes (outra versão do vídeo)"), r.pecas.n + 1);
      else if (r.escala != 1.0)
        snprintf(msg, sizeof msg, i18n("Legenda sincronizada (%+.1f s, outra taxa de quadros)"), r.atrasoMs / 1000.0);
      else snprintf(msg, sizeof msg, i18n("Legenda sincronizada (%+.1f s)"), r.atrasoMs / 1000.0);
      player_toast(msg, 4500);
    }
    guardarSync(LEGMEMO_AUTO);
    // Against the embedded track only a window was compared: keep checking.
    conferir = r.tipoRef == AS_REF_EMBUTIDA && refEmbutida(&conferirRef);
    conferirAte = r.conferidoAte;
  } else if (autoPedidoManual)
    player_toast(i18n("Não deu para sincronizar com segurança. Use CH + / CH − para ajustar."), 6000);
  else dicaSync();
  autoPedidoManual = 0;
}

// --- QUICK TIMING CARD -------------------------------------------------------
// CH + / CH − (PAGE UP / DOWN on a keyboard) open this card at any moment of
// playback without changing anything; while it is open they shift the
// subtitle by 0.1 s. It also opens from the timing button of Audio and
// subtitles. On the card: UP/DOWN pick the row, LEFT/RIGHT 0.1 s or the
// previous/next subtitle, OK or BACK closes. It stays open until closed, so
// several delays or subtitles can be tried in a row. The card sits at the top so the line being fixed
// stays visible at the bottom.
#define FX_TEMPO_MS 15000u
int faixas_tempo_aberto(void) { return tempoAberto || tempoAnim > .01f; }

static void mudarAtraso(int ms) {
  VideoLegendaEstilo *e = player_leg_estilo();
  e->atrasoMs += ms;
  if (e->atrasoMs > 180000) e->atrasoMs = 180000;
  if (e->atrasoMs < -180000) e->atrasoMs = -180000;
  // The viewer took over: an automatic run in flight must not undo this.
  autosync_cancelar(); autoPendente = 0; conferir = 0;
  player_leg_estilo_mudou();
  syncSujo = 1; syncMudouEm = SDL_GetTicks();
}

static void abrirTempo(int comPrazo) {
  tempoAberto = 1;
  tempoAte = comPrazo ? SDL_GetTicks() + FX_TEMPO_MS : 0;
  player_esconder_controles();
}

static void fecharTempo(void) {
  tempoAberto = 0;
  if (syncSujo) guardarSync(LEGMEMO_MANUAL);
}

// SUBTITLE ROW of the card: the previous/next subtitle of the same group as
// the one on screen (same language, or the embedded tracks), wrapping around.
static int tempoLinha;   // 0 timing, 1 subtitle
static void trocarLegendaVizinha(int dir) {
  int ativa = legendaAtiva(), g, total, o = 0, nova;
  montarGrupos();
  g = grupoDaFaixa(ativa);
  if (ativa < 0 || g <= 0 || g >= nGrupos || (total = grupos[g].total) < 2) {
    player_toast(i18n("Não há outra legenda neste idioma."), 2500);
    return;
  }
  for (int k = 0; k < total; k++) if (faixaDaOpcao(g, k) == ativa) { o = k; break; }
  nova = faixaDaOpcao(g, (o + dir + total) % total);
  if (nova < 0 || nova == ativa) return;
  // The viewer chose: no automatic swap afterwards, only a timing check.
  legAuto = 0; legEscolhaAuto = 0;
  escolherLegenda(nova);
  lembrarEscolha(nova);
}

int faixas_tempo_evento(const SDL_Event *ev) {
  SDL_Keycode k;
  int sc, ch;
  if (ev->type != SDL_KEYDOWN) return 0;
  k = ev->key.keysym.sym; sc = ev->key.keysym.scancode;
  ch = sc == NV_SCANCODE_CH_UP ? 1 : sc == NV_SCANCODE_CH_DOWN ? -1
     : k == SDLK_PAGEUP ? 1 : k == SDLK_PAGEDOWN ? -1 : 0;
  if (tempoAberto) {
    int lado = k == SDLK_RIGHT ? 1 : k == SDLK_LEFT ? -1 : 0;
    if (tempoAte) tempoAte = SDL_GetTicks() + FX_TEMPO_MS;
    if (ch) { mudarAtraso(ch * 100); return 1; }
    if (k == SDLK_UP || k == SDLK_DOWN) { tempoLinha = k == SDLK_DOWN; return 1; }
    if (lado) {
      if (tempoLinha) trocarLegendaVizinha(lado);
      else mudarAtraso(lado * 100);
      return 1;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_ESCAPE ||
        k == SDLK_AC_BACK || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) { fecharTempo(); return 1; }
    return 0;
  }
  if (!ch || aberta || !player_aberto() || player_mini_ativo() || player_id_canal()[0]) return 0;
  if (legendaAtiva() < 0) {
    player_toast(i18n("Ligue uma legenda para ajustar a sincronia."), 3000);
    return 1;
  }
  // The first press only opens the card; presses while it is open shift.
  tempoLinha = 0;
  abrirTempo(0);
  return 1;
}

static void atualizarTempo(float dt) {
  if (tempoAberto && (legendaAtiva() < 0 || !player_aberto())) fecharTempo();
  if (tempoAberto && tempoAte && (Sint32)(SDL_GetTicks() - tempoAte) >= 0) fecharTempo();
  tempoAnim = anim_mola(tempoAnim, tempoAberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
}

void faixas_tempo_desenhar(Uint32 agora) {
  const VideoLegendaEstilo *e = player_leg_estilo();
  float a = tempoAnim, fr, fg, fb;
  char valor[32], sub[96], nome[200];
  (void)agora;
  if (a < .01f) return;
  corFocoFaixa(&fr, &fg, &fb);
  GfxRect c = { (NV_TELA_W - 760) * .5f, 48.0f - 16.0f * (1.0f - a), 760.0f, 262.0f };
  gfx_cor(c, .12f, .045f, .048f, .056f, .97f * a);
  gfx_anel(c, .12f, 1, 1, 1, 1, .14f * a);
  // Row 0: timing.
  { GfxRect l = { c.x + 16, c.y + 16, c.w - 32, 112 };
    if (!tempoLinha) gfx_cor(l, .18f, 1, 1, 1, .07f * a);
    txt_desenhar_alpha(txt_linha(TXT_PG_ROTULO, i18n("Sincronia da legenda"), 170, 170, 175, 255),
                       l.x + 20, l.y + 10, a);
    if (!e->atrasoMs) snprintf(valor, sizeof valor, "0.0 s");
    else if (e->atrasoMs % 100) snprintf(valor, sizeof valor, "%+.2f s", e->atrasoMs / 1000.0);
    else snprintf(valor, sizeof valor, "%+.1f s", e->atrasoMs / 1000.0);
    TxtLinha v = txt_linha(TXT_TITULO2, valor, 255, 255, 255, 255);
    txt_desenhar_alpha(v, l.x + 20, l.y + 42, a);
    snprintf(sub, sizeof sub, "%s%s",
             i18n(!e->atrasoMs ? "Tempo original" : e->atrasoMs > 0 ? "Legenda mais tarde" : "Legenda mais cedo"),
             player_leg_escala() != 1.0 ? i18n(" · taxa de quadros corrigida") : "");
    txt_desenhar_alpha(txt_linha(TXT_PG_FIM, sub, 200, 200, 205, 255), l.x + 36 + v.w, l.y + 62, a);
    if (!tempoLinha) {
      TxtLinha d = txt_linha(TXT_PG_FIM, "◀ ▶  0.1 s", 235, 235, 240, 255);
      txt_desenhar_alpha(d, l.x + l.w - 20 - d.w, l.y + 62, a);
    } }
  // Row 1: which subtitle.
  { GfxRect l = { c.x + 16, c.y + 136, c.w - 32, 76 };
    const char *marca = NULL, *rot;
    int ativa = legendaAtiva();
    if (tempoLinha) gfx_cor(l, .24f, 1, 1, 1, .07f * a);
    rot = ativa >= 0 ? rotuloLegenda(ativa, &marca) : "";
    snprintf(nome, sizeof nome, "%s%s%s", rot, marca && *marca ? " · " : "", marca ? marca : "");
    txt_desenhar_alpha(txt_linha(TXT_PG_ROTULO, i18n("Legenda"), 170, 170, 175, 255), l.x + 20, l.y + 8, a);
    txt_desenhar_alpha(txt_linha_corta(TXT_BODY, nome, 245, 245, 245, 255, l.w - 200), l.x + 20, l.y + 34, a);
    if (tempoLinha) {
      TxtLinha d = txt_linha(TXT_PG_FIM, i18n("◀ ▶  trocar"), 235, 235, 240, 255);
      txt_desenhar_alpha(d, l.x + l.w - 20 - d.w, l.y + 40, a);
    } }
  { const char *dicas[3] = { i18n("▲ ▼ escolher linha"), "CH + / CH −  0.1 s", i18n("OK pronto") };
    float x = c.x + 36;
    for (int i = 0; i < 3; i++) {
      TxtLinha l = txt_linha(TXT_PG_FIM, dicas[i], 140, 140, 145, 255);
      txt_desenhar_alpha(l, x, c.y + 224, a);
      x += l.w + 44;
    } }
  (void)fr; (void)fg; (void)fb;
}

void faixas_atualizar(float dt,Uint32 agora) {
  anim=anim_mola(anim,aberta?1.0f:0.0f,dt,NV_MOLA_TELA);
  legendaAutomatica(agora);
  preferirEmbutida();
  autoSincronizar();
  atualizarTempo(dt);
  subtitle_engine_tick(player_posicao_legenda_seg(), player_leg_estilo()->atrasoMs);
  if(subtitle_engine_take_error())player_toast(i18n("Não foi possível carregar esta legenda"),5000);
}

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
                         int recomendado, float a) {
  GfxRect r = { x, y, w, 70 };
  float fr, fg, fb;
  corFocoFaixa(&fr, &fg, &fb);
  if (focado) {
    gfx_cor(r, .27f, fr, fg, fb, a);
    gfx_anel(r, .27f, 2, fr, fg, fb, a);
  } else if (ativo) gfx_cor(r, .27f, fr, fg, fb, .13f * a);
  int c = focado ? ajustes_tinta_foco() : apagado ? 128 : 245;
  int s = focado ? ajustes_tinta_foco2() : apagado ? 112 : 170;
  float textoW = w - (recomendado > 0 ? (ativo ? 222 : 182) : (ativo ? 104 : 52));
  txt_desenhar_alpha(txt_linha_corta(TXT_BODY, rot, c,c,c,255,textoW),
                    x+22, y+(sub && *sub ? 6 : 19), a);
  if (sub && *sub)
    txt_desenhar_alpha(txt_linha_corta(TXT_PG_FIM, sub, s,s,s,255,textoW),
                      x+22, y+37, a);
  if (recomendado > 0) {
    float bx = x+w-(ativo ? 202.f : 164.f);
    GfxRect selo = {bx,y+17,142,36};
    gfx_cor(selo,.24f,.10f,.75f,.24f,.24f*a);
    gfx_anel(selo,.24f,1,.14f,.94f,.35f,.82f*a);
    TxtLinha texto = txt_linha(TXT_PG_ROTULO,i18n("Recomendada"),
                               130,244,160,255);
    txt_desenhar_alpha(texto,bx+(142-texto.w)*.5f,y+21,a);
  }
  if (ativo)
    txt_desenhar_alpha(txt_linha(TXT_BODY,"✓",c,c,c,255),x+w-43,y+17,a);
}

static void linhaEstilo(float x, float y, float w, int i, int focado, float a) {
  char valor[64];
  int apagado = 0;
  valorEstilo(i,valor,sizeof valor);
  if (i == FX_EST_SYNC || i == FX_EST_AUTO || i == FX_N_ESTILO-1) {
    linhaPainel(x,y,w,i18n(EST_ROT[i]),valor,focado,0,apagado,-1,a);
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

// --- THE 1.6 SHEET -----------------------------------------------------------
//
// Measured on Roro's recording of Better Nuvio 1.6.18: no panel box. The film
// (paused) darkens toward the bottom, "Audio and subtitles" sits at the left
// margin over three columns: AUDIO, SUBTITLES (languages with a count) and the
// focused language's tracks. The focused row is a white pill with dark text;
// the chosen one carries a check. A round settings button at the right opens
// the subtitle style page.
#define F16_TITULO_Y 548.0f
#define F16_CAB_Y    628.0f
#define F16_LIN_Y    670.0f
#define F16_LIN_H    76.0f
#define F16_FIM      1060.0f
static const float F16_X[3] = { 96.0f, 580.0f, 1064.0f };
static const float F16_W[3] = { 448.0f, 448.0f, 760.0f };

static void linha16(float x, float y, float w, const char *rot, const char *sub,
                    const char *dir, int focado, int ativo, int recomendado, float a) {
  GfxRect r = { x, y, w, F16_LIN_H - 8.0f };
  int c = focado ? 22 : 242, s2 = focado ? 90 : 160;
  float fim = x + w - 22.0f;
  if (focado) gfx_cor(r, .24f, 1, 1, 1, .95f * a);
  else if (ativo) gfx_cor(r, .24f, 1, 1, 1, .09f * a);
  if (ativo) {
    float cc = c / 255.0f;
    gfx_icone((GfxRect){ fim - 26.0f, y + (r.h - 26.0f) * 0.5f, 26.0f, 26.0f }, "check", cc, cc, cc, a);
    fim -= 58.0f;
  }
  if (dir && *dir) {
    TxtLinha d = txt_linha(TXT_PG_FIM, dir, s2, s2, s2, 255);
    txt_desenhar_alpha(d, fim - d.w, y + (r.h - d.h) * 0.5f, a);
    fim -= d.w + 18.0f;
  }
  if (recomendado) {
    TxtLinha l = txt_linha(TXT_PG_ROTULO, i18n("Recomendada"), focado ? 20 : 130, focado ? 120 : 244, focado ? 50 : 160, 255);
    GfxRect selo = { fim - l.w - 20.0f, y + (r.h - 32.0f) * 0.5f, l.w + 20.0f, 32.0f };
    gfx_cor(selo, .5f, .10f, .75f, .24f, .22f * a);
    txt_desenhar_alpha(l, selo.x + 10.0f, selo.y + (32.0f - l.h) * 0.5f, a);
    fim = selo.x - 14.0f;
  }
  { float tw = fim - (x + 22.0f);
    TxtLinha t = txt_linha_corta(TXT_BODY, rot ? rot : "", c, c, c, 255, tw);
    if (sub && *sub) {
      TxtLinha u = txt_linha_corta(TXT_PG_FIM, sub, s2, s2, s2, 255, tw);
      float tot = t.h + u.h, y0 = y + (r.h - tot) * 0.5f;
      txt_desenhar_alpha(t, x + 22.0f, y0, a);
      txt_desenhar_alpha(u, x + 22.0f, y0 + t.h, a);
    } else txt_desenhar_alpha(t, x + 22.0f, y + (r.h - t.h) * 0.5f, a); }
}

static void cabecalho16(int col, const char *rot, float a) {
  char up[96]; int i = 0;
  for (; rot[i] && i < (int)sizeof up - 1; i++) up[i] = (rot[i] >= 'a' && rot[i] <= 'z') ? rot[i] - 32 : rot[i];
  up[i] = 0;
  txt_desenhar_alpha(txt_linha_corta(TXT_PG_ROTULO, up, 175, 175, 180, 255, F16_W[col] - 22.0f),
                     F16_X[col] + 6.0f, F16_CAB_Y, a);
}

static void desenharFolha16(float a) {
  int vis = (int)((F16_FIM - F16_LIN_Y) / F16_LIN_H);
  int ativoGrupo = grupoDaFaixa(legendaAtiva()), nA = video_n_audio();
  // Film darkened: a light wash over everything plus a deep veil from the
  // middle down, so the columns read on any scene.
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, .22f * a);
  gfx_rect((GfxRect){ 0, 360, NV_TELA_W, NV_TELA_H - 360 }, 0, GFX_VEU_BAIXO, 0, 0, 0, 0.0f, 0, 0, 0, .96f * a);
  gfx_rect((GfxRect){ 0, 620, NV_TELA_W, NV_TELA_H - 620 }, 0, GFX_VEU_BAIXO, 0, 0, 0, 0.0f, 0, 0, 0, .55f * a);
  txt_desenhar_alpha(txt_linha(TXT_PLR_TITULO, i18n("Áudio e legendas"), 255, 255, 255, 255),
                     F16_X[0], F16_TITULO_Y, a);
  // Header buttons: subtitle timing, then settings (style, sync, font).
  for (int q = 2; q >= 1; q--) {
    GfxRect b = { 1824.0f - 64.0f - (q == 2 ? 84.0f : 0.0f), F16_TITULO_Y + 4.0f, 64.0f, 64.0f };
    int f = focoCabecalho == q;
    float t = f ? .08f : 1.0f;
    gfx_cor(b, .5f, 1, 1, 1, (f ? .95f : .16f) * a);
    gfx_icone((GfxRect){ b.x + 17.0f, b.y + 17.0f, 30.0f, 30.0f },
              q == 2 ? "plr_timer" : "plr_sliders-horizontal", t, t, t, a);
    if (f) {
      TxtLinha l = txt_linha(TXT_PG_FIM, i18n(q == 2 ? "Sincronia da legenda" : "Ajustes de legenda"),
                             235, 235, 235, 255);
      float x0 = 1824.0f - 64.0f - 84.0f;
      txt_desenhar_alpha(l, x0 - 18.0f - l.w, b.y + (b.h - l.h) * 0.5f, a);
    }
  }
  // AUDIO
  cabecalho16(0, i18n("Áudio"), a);
  if (!nA)
    txt_bloco(TXT_PG_FIM, i18n("Nenhuma faixa de áudio disponível nesta fonte."),
              160, 160, 165, F16_X[0] + 6.0f, F16_LIN_Y + 16.0f, F16_W[0] - 12.0f, 28, a, 2);
  else {
    rolagem[0] = rolarPara(foco[0] < nA ? foco[0] : nA - 1, nA, vis, rolagem[0]);
    gfx_recorte(F16_X[0], F16_LIN_Y, F16_W[0], F16_FIM - F16_LIN_Y);
    for (int i = rolagem[0]; i < nA && i < rolagem[0] + vis; i++) {
      const VideoFaixa *f = video_audio(i);
      linha16(F16_X[0], F16_LIN_Y + (i - rolagem[0]) * F16_LIN_H, F16_W[0],
              f ? f->rotulo : "", f ? i18n(ling_nome(f->idioma)) : "", NULL,
              !focoCabecalho && naAudio && foco[0] == i, i == video_audio_atual(), 0, a);
    }
    gfx_sem_recorte();
  }
  // SUBTITLES: languages
  cabecalho16(1, i18n("Legendas"), a);
  rolagemIdioma = rolarPara(focoIdioma, nGrupos, vis, rolagemIdioma);
  gfx_recorte(F16_X[1], F16_LIN_Y, F16_W[1], F16_FIM - F16_LIN_Y);
  for (int g = rolagemIdioma; g < nGrupos && g < rolagemIdioma + vis; g++) {
    char n[16] = "";
    if (g) snprintf(n, sizeof n, "%d", grupos[g].total);
    linha16(F16_X[1], F16_LIN_Y + (g - rolagemIdioma) * F16_LIN_H, F16_W[1], grupos[g].nome, NULL, n,
            !focoCabecalho && !naAudio && !focoOpcoes && focoIdioma == g,
            g == ativoGrupo, 0, a);
  }
  gfx_sem_recorte();
  // Tracks of the focused language.
  if (focoIdioma <= 0 || focoIdioma >= nGrupos || !grupos[focoIdioma].total) return;
  cabecalho16(2, grupos[focoIdioma].nome, a);
  if (focoOpcao >= grupos[focoIdioma].total) focoOpcao = grupos[focoIdioma].total - 1;
  if (focoOpcao < 0) focoOpcao = 0;
  rolagemOpcao = rolarPara(focoOpcao, grupos[focoIdioma].total, vis, rolagemOpcao);
  { int melhor = melhorLegendaGrupo(focoIdioma);
    gfx_recorte(F16_X[2], F16_LIN_Y, F16_W[2], F16_FIM - F16_LIN_Y);
    for (int o = rolagemOpcao; o < grupos[focoIdioma].total && o < rolagemOpcao + vis; o++) {
      int i = faixaDaOpcao(focoIdioma, o);
      const char *marca = NULL, *rot = rotuloLegenda(i, &marca);
      char sub[200];
      if (!marca) marca = i < video_n_legenda() ? i18n("Incorporada") : "OpenSubtitles";
      if (i >= video_n_legenda()) {
        const Legenda *l = addons_legenda(i - video_n_legenda());
        const char *meta = l ? subtitle_metadata(l) : "";
        snprintf(sub, sizeof sub, "%s%s%s", marca, meta && *meta ? " · " : "", meta ? meta : "");
      } else snprintf(sub, sizeof sub, "%s", marca);
      linha16(F16_X[2], F16_LIN_Y + (o - rolagemOpcao) * F16_LIN_H, F16_W[2], rot, sub, NULL,
              !focoCabecalho && !naAudio && focoOpcoes && focoOpcao == o, i == legendaAtiva(),
              i == melhor, a);
    }
    gfx_sem_recorte(); }
}

void faixas_desenhar(Uint32 agora) {
  (void)agora;
  if (anim < .01f) return;
  float a = anim, h, y, contentX = FX_X + 32, contentW = FX_W - 64;
  int nAudio = video_n_audio();
  montarGrupos();
  if (focoIdioma >= nGrupos) focoIdioma = nGrupos - 1;
  if (!paginaEstilo && !paginaMix && !syncFala) { desenharFolha16(a); return; }
  if (modo) h = paginaEstilo || focoIdioma > 0 ? 850 : 152 + nGrupos*FX_LINHA;
  else h = paginaMix ? 340 : fmaxf(260,152+nAudio*FX_LINHA);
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
                i18n("Indisponível neste dispositivo"),0,0,1,-1,a);
    linhaPainel(contentX,inicio+FX_LINHA,contentW,
                i18n("Salvar amplificação: Desligado"),
                i18n("A mixagem não está disponível no player nativo"),0,0,1,-1,a);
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
          : i18n("Aperte OK no início da fala e escolha a fala correspondente.");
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
}
