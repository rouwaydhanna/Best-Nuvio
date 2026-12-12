// Home nativa compatível com a interface moderna do Nuvio 1.0.1 legacy:
// hero no topo, navegacao superior e fileiras horizontais de posters. A
// infraestrutura nativa cuida de cache assíncrono, foco e transições.
#include "skeleton.h"
#include "home.h"
#include "missing_art.h"
#include "live_color.h"
// NV_LIGHT (tools/tizen.sh --leve): build de diagnostico sem a animacao do
// cartaz em foco, um dos suspeitos do travamento de #72.
#ifdef NV_LIGHT
#  define NV_NO_GIF 1
#else
#  define NV_NO_GIF 0
#endif
#include "trakt.h"
#include "simkl.h"
#include "lang.h"
#include "cat_order.h"
#include "home_state.h"
#include "art_cache.h"
#include "rows.h"
#include "resume.h"
#include "see_all.h"
#include "ctxmenu.h"
#include "milestone.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "settings.h"
#include "cw_order.h"
#include "catalog.h"
#include "hero_art.h"
#include "collections.h"
#include "addons.h"   /* addons_name_by_id: o addon de um grupo de colecoes */
#include "gif.h"
#include "gif_collection.h"
#include "badges.h"
#include "available.h"
#include "new_episode.h"
#include "card_label.h"
#include "schedule.h"
#include "profiles.h"
#include "imdb_ep.h"
#include "extras.h"
#include "director.h"
#include "discovery.h"
#include "home_local.h"
#include "data.h"
#include "trend.h"
#include <strings.h>
// Declarado a mao em vez de incluir detail.h: aquele header inclui ESTE (por
// causa do HomeItem), e o ciclo so nao explode por causa das guardas. Uma
// funcao de uma linha nao vale amarrar os dois arquivos.
float detail_progress(void);
int detail_is_open(void);
int player_is_open(void);
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include "trailer.h"
#include "screensaver.h"
#include "trailer_imdb.h"
#include "trailer_apple.h"
#include "trailer_source.h"
#include "pointer.h"

#define MAX_ART   64
// 16, o teto do web para ESTE runtime: HOME_MAX_ROWS_LEGACY_TV em
// js/ui/screens/home/homeConstants.js, que e o ramo escolhido por
// isLegacyTvRuntime(). O HOME_MAX_ROWS_DEFAULT de 40 e do navegador de mesa.
#define MAX_ROW    32
// 13 e nao 12: sao 12 CARTAZES mais a coluna do card "Ver tudo", que ocupa a
// posicao seguinte a ultima arte. Com 12 aqui, animFocus[r][12] escrevia fora do
// vetor — o card nunca acendia ao receber foco e a memoria do vizinho era
// corrompida em silencio.
#define MAX_CARDS 33
#define CW_PAGE 12
// A faixa editorial precisa de uma terceira alternativa para não terminar
// visualmente depois de apenas dois cards. Quando o catálogo que virou
// destaque entrega menos que isso, completamos com títulos já publicados no
// catálogo seguinte — sem inventar item, arte ou metadado.
#define HIGHLIGHT_OPTIONS 3

typedef struct {
  char title_text[96];
  KindRow kind;
  int n;
  // A retomada possui a lista completa, mas libera a navegacao em paginas.
  // 1 = continuar; 2 = proximos episodios. Os indices vivem fora do vetor
  // curto das fileiras comuns e as animacoes usam somente slots visiveis.
  int total, listContinues;
  // Primeiro item DESTA fileira no catalogo. Antes o desenho fazia `r * 8 + c`,
  // ou seja, cada fileira era uma janela fixa de 8 no vetor plano — o que so
  // funcionava porque as fileiras eram quatro e cravadas. Com as fileiras
  // vindo dos catalogos dos addons cada uma tem tamanho proprio.
  int ini;
  // O card "Ver tudo" ocupa a coluna `n` (a seguinte a ultima arte). Guardado
  // por fileira porque so as que vieram de catalogo de addon o tem.
  int seeAll;
  char base[600], catId[96];
  // "movie" | "series" do CATALOGO. O `tipo` acima e a forma do card
  // (retrato/deitado), que e outra coisa — nao da para deduzir um do outro.
  char catKind[8];
  // Chave do catalogo desta fileira. Existe para o foco sobreviver a uma
  // republicacao: a descoberta agora publica a cada fileira que chega da rede,
  // e reencontrar por INDICE nao serve — uma fileira nova pode entrar no meio,
  // porque a ordem sai de art/fileiras.txt.
  char key2[192];
  int folders[MAX_CARDS];
  int stackN;
  // Normalmente os itens de uma fileira são contíguos em `cat[]` e `ini` basta.
  // A faixa de destaque pode ganhar uma alternativa de outro catálogo quando a
  // fonte original tem só dois itens; neste caso guardamos os índices reais,
  // preservando identidade, arte e navegação do título.
  int items[MAX_CARDS];
  int usesItems;
  // Formato das capas de uma colecao: 0 ainda sem arte, 1 retrato,
  // 2 quadrado, 3 paisagem 4:3, 4 paisagem 16:9. A colecao pode conter fotos de pessoas ou
  // banners largos; o formato nao pode ser fixo para todas as fileiras.
  int formatCollection;
  // Fator de TAMANHO desta fileira, escolhido em Ajustes (rows.c). Fica no
  // Fileira e nao numa consulta por chave dentro do desenho: widthOf/heightOf
  // sao chamadas varias vezes por fileira por QUADRO, e cada consulta por chave
  // custa um mutex e uma varredura de 64 strings. 0 = nunca preenchido, lido
  // como 1.0 — e o caso da tabela de reserva abaixo e das fileiras montadas com
  // `Fileira v={0}`.
  float scale;
  // SCHEDULE ROW (ROW_SCHEDULE_KEY): 1 = draw the timeline strip above the
  // cards. Per card: the local day it airs ("2026-12-09"), the airing instant
  // (UTC seconds, 0 = only the day is known) and the episode.
  int schedule;
  char agDay[MAX_CARDS][12];
  long long agInst[MAX_CARDS];
  short agT[MAX_CARDS], agE[MAX_CARDS];
  signed char agSit[MAX_CARDS];   // AgStatus, for cards with no date
  signed char agMovie[MAX_CARDS], agLanc[MAX_CARDS];   // movie card + AgLanc
} Row;

static int cwHome[CAT_MAX], nextHome[CAT_MAX], nNextHome;
static int rowItemIndex(const Row *f, int column) {
  if (!f || column < 0 || column >= (f->listContinues ? f->total : f->n)) return -1;
  if (f->listContinues) return f->listContinues == 1 ? cwHome[column] : nextHome[column];
  return f->usesItems ? f->items[column] : f->ini + column;
}

static char bd[MAX_ART][512];    int nBd = 0;    // backdrops 16:9
static char pst[MAX_ART][512];   int nPst = 0;   // posters 2:3

// RESERVA, e so isso: e o que a home mostra enquanto a rede nao respondeu, ou
// quando nao respondeu nenhuma. As fileiras de verdade vem de cat_row(),
// montadas em discovery.c a partir dos catalogos que os addons declaram.
// SEM "Continuar assistindo" AQUI, e a ausencia e o conserto.
//
// Esta tabela e a reserva mostrada enquanto a rede nao respondeu, e ela aponta
// para as primeiras posicoes do catalogo DO PACOTE. Chamar essas posicoes de
// "Continuar assistindo" dizia ao usuario que aqueles eram OS TITULOS DELE pela
// metade — quando sao os quarenta titulos de demonstracao de quem empacotou. No
// primeiro arranque, antes de a conta responder, a home abria com o "continue
// assistindo" de um estranho. E o issue #19.
//
// As outras tres continuam: "Popular" e "Em alta" sao uma vitrine e nao afirmam
// pertencer a ninguem. A fileira de continuar so nasce de progresso de verdade
// — progress.c, a conta ou o Trakt — em montarContinuar (discovery.c).
static Row rows[MAX_ROW] = {
  { .title_text="Popular - Movies", .kind=ROW_NORMAL, .n=8, .ini=0 },
  { .title_text="Popular - S\xc3\xa9rie", .kind=ROW_NORMAL, .n=8, .ini=8 },
  { .title_text="Trending", .kind=ROW_NORMAL, .n=8, .ini=16 },
};
static int nRows = 3;
static int resumeIndex = -1;
static char resumeId[64];
static unsigned resumeRev, resumeApplied;
static int requestSocial;
static int requestPersonSocial;
static CatItem personSocial;
int home_asked_person_social(CatItem *out2) {
  if (!requestPersonSocial) return 0;
  requestPersonSocial=0; if(out2)*out2=personSocial; return 1;
}
int home_asked_social(void) { int v=requestSocial;requestSocial=0;return v; }

// Pedido de abrir o GUIA DE CANAIS: o "Ver tudo" de uma fileira de canal nao
// leva a grade de cartazes — leva ao guia, e o OK num cartao de canal abre o
// guia ja focado nele. `guideId` guarda o id para guide_focus_id.
static int requestGuide;
static int requestSchedule;
int home_asked_schedule(void) { int v = requestSchedule; requestSchedule = 0; return v; }
static char guideId[80];
static int rowEhChannel(const Row *f) {
  return f && (!strcmp(f->catKind, "channel") || !strcmp(f->catKind, "tv"));
}
int home_asked_guide(char *id, int size) {
  if (!requestGuide) return 0;
  requestGuide = 0;
  if (id && size > 0) { snprintf(id, (size_t)size, "%s", guideId); guideId[0] = 0; }
  return 1;
}

// Classifica somente os nomes públicos do catálogo. Nunca inspeciona a URL
// (que pode conter tokens) nem inventa premiações ou disponibilidade.
static int containsName(const char *name_str, const char *term) {
  size_t n = strlen(term);
  for (; name_str && *name_str; name_str++) {
    size_t i;
    for (i = 0; i < n && name_str[i] &&
         tolower((unsigned char)name_str[i]) == (unsigned char)term[i]; i++) {}
    if (i == n) return 1;
  }
  return 0;
}
static KindRow profileCatalog(const char *name_str) {
  static const char *awards[] = {"oscar", "academy", "award", "premia", "cannes", "golden globe"};
  static const char *services[] = {"netflix", "disney", "prime video", "amazon", "apple tv", "hbo", "max -", "paramount", "globoplay", "mubi", "crunchyroll"};
  // Top 100 / Top 10 viram a pilha com ranking. Detecta pelo titulo que o
  // catalogo trouxe (ex: "Top 100 · Movies"), nao pelo id — o id e do addon e
  // pode ser qualquer coisa.
  if (containsName(name_str, "top 100") || containsName(name_str, "top100") ||
      containsName(name_str, "top 10") || containsName(name_str, "top10"))
    return ROW_TOP10;
  for (size_t i = 0; i < sizeof awards / sizeof awards[0]; i++)
    if (containsName(name_str, awards[i])) return ROW_COLLECTION;
  for (size_t i = 0; i < sizeof services / sizeof services[0]; i++)
    if (containsName(name_str, services[i])) return ROW_SERVICE;
  return ROW_NORMAL;
}
static int editorial(KindRow t) {
  return t == ROW_HIGHLIGHT || t == ROW_HIGHLIGHT_SQUARE
      || t == ROW_COLLECTION || t == ROW_SERVICE
      || t == ROW_SOCIAL;
}


static Focus focus;
static HomeItem itemFocus;      // preenchido durante o desenho, lido pela transicao
static int  hasItemFocus = 0;
static float animFocus[MAX_ROW][MAX_CARDS];
// MICRO-ANIMACOES DE CARD (reveal.h). Um registro por lugar da grade para a
// arte chegando; um so para a luz do foco, porque so ha um card em foco; e o
// instante em que cada fileira comecou a entrar (0 = ja entrou).
static RevealArt  revArt[MAX_ROW][MAX_CARDS];
static int cardColumn[MAX_ROW][MAX_CARDS];
static int cardSlot(int r, int c) {
  int s=c%MAX_CARDS;
  if(cardColumn[r][s]!=c) {
    cardColumn[r][s]=c;animFocus[r][s]=0;
    memset(&revArt[r][s],0,sizeof revArt[r][s]);
  }
  return s;
}
static float *cardFocus(int r,int c) { return &animFocus[r][cardSlot(r,c)]; }
static RevealArt *cardReveal(int r,int c) { return &revArt[r][cardSlot(r,c)]; }

static void homeFreeUntil(int r,int column) {
  if(r<0 || r>=nRows)return;
  Row *f=&rows[r];
  if(!f->listContinues || column<f->n || f->n>=f->total)return;
  int n=(column/CW_PAGE+1)*CW_PAGE;
  f->n=n<f->total?n:f->total;
  focus.nColumns[r]=f->n;
}
static RevealSweep revSweep = { -1, 0, 0 };
static Uint32      rowEntersEm[MAX_ROW];
static int         rowNBefore[MAX_ROW];
// Ultimo quadro em que as fileiras foram desenhadas. Uma ausencia longa (a
// home escondida atras do player, de Ajustes, da selecao de perfil) faz as
// fileiras visiveis entrarem de novo, em cascata, na volta.
static Uint32      rowsViewsEm;
static float scrollX[MAX_ROW];
static float scrollY = 0.0f;
// Velocidades das molas de 2a ordem do deslize. Ficam ao lado da posicao
// porque anim_spring2() precisa das duas. Ver anim.h.
static float velX[MAX_ROW];
// Fileiras que o limite cortou na ultima montagem — colecoes incluidas. Ver o
// comentario no corte, em rebuild().
static int   cutByLimit;
static float velY = 0.0f;
static int quit = 0, requestOpen = 0, requestPlay = 0, requestMenu = 0;
// VOLTAR NA HOME PEDE CONFIRMACAO. Ver home_event; o aviso e desenhado em
// home_draw enquanto a janela esta aberta.
#define HOME_QUIT_MS 3000
static Uint32 quitAskedEm;
static Uint32 okSince = 0;
static int okPressing = 0;
static int okLongFired = 0;
static int okConsumeRelease = 0;
static float okHold = 0.0f;

// --- hero-carrossel ---
// O DESTAQUE E A PRIMEIRA FILEIRA DA HOME, e nao um cabecalho decorativo.
//
// Pedido do dono: "o hero ficar uma fileira que a gente pode ir trocando para o
// lado e com o botao de reproduzir; quando descer fica normal como ja ta".
//
// A alternativa era transformar o destaque na fileira 0 de verdade, dentro de
// `fileiras[]`. Nao serve: aquele vetor e a lista de CATALOGOS (cada fileira
// tem base, catId, cards e rolagem horizontal propria), e o destaque nao tem
// nada disso — ele tem um item por vez e ocupa a tela. Um bit de estado ao lado
// do foco descreve melhor o que a tela faz: existe um degrau ACIMA da fileira 0.
static int focusHero = 1;
// 1.6: 0..1, how much the cards outside focus are dimmed. Eases toward 1 while
// focus is in the rows (and the setting is on), toward 0 on the spotlight.
static float darkenFocus;
// Spotlight page dots: how "current" each dot is (0 = dot, 1 = pill). Springs,
// so the pill stretches into the new dot while the old one shrinks and fades.
static float pointA[16], pointV[16];
#define NV_DARKENS_OUTSIDE 0.32f
// Quando a ultima tecla foi vista. O carrossel do destaque so anda depois de o
// controle ficar QUIETO: com o destaque em foco ha um contador na tela ("3 / 10")
// e uma arte que a pessoa escolheu — trocar por baixo dela a cada sete segundos
// le como a TV desobedecendo, e cada troca custa uma textura de 1920 (~8 MB),
// que na C9 (teto de 128 MB) despeja os cartazes visiveis.
//
// NUNCA fica em 0 depois da home viva: static zero fazia `agora - 0 >= 12 s`
// virar verdade assim que o arranque (login + catalogo) passava de 12 s, e o
// carrossel avancava no MESMO instante em que a home assentava — matando a
// janela do trailer do destaque (#86: detalhe toca, hero nao inicia).
static Uint32 heroUltKey;
#define HOME_HERO_IDLE_MS 12000
// Quantos titulos o destaque percorre com a seta. O carrossel automatico
// atravessava o catalogo inteiro (281 titulos na conta do dono) — invisivel
// enquanto ninguem contava, mentira assim que aparece um "3 / 281" na tela e a
// pessoa tenta chegar ao fim.
#define HOME_HERO_LIST 10
static int heroCurrent = 0, heroPrev = 0;
// Direction of the last Left/Right on the spotlight: the neighbour on that
// side is pre-decoded first (see the 1.6 neighbour warm-up in drawHero).
static int heroLastStep = 1;
static char artHeroView[512];
// Candidato a heroi e desde quando ele e o candidato. Ver NV_HERO_REST_MS.
static int    heroPending = 0;
static Uint32 heroPendingEm = 0;
// ARTE JA ESCOLHIDA MAS AINDA NAO NO AR.
//
// O repouso de NV_HERO_REST_MS decide QUANDO trocar; isto decide SE ja da
// para trocar. Antes, no instante do repouso a arte velha comecava a apagar e a
// nova so aparecia quando a textura ficasse pronta — no meio ficava VAZIO, e
// andando depressa pela fileira o dono via o fundo piscar entre uma arte e
// outra. Agora a velha fica NO LUGAR ate a nova estar decodificada; so entao a
// troca comeca. Andar rapido deixa de mexer no fundo.
static int    heroWanted = -1;
// Quando heroWanted foi anunciado. E o relogio do teto de NV_HERO_WAIT_MS.
static Uint32 heroWantedEm = 0;
// Telemetria da espera do heroi — ver o bloco que a imprime, no desenho.
static int heroOverflowed, heroWaitN, heroWaitOverflows;
static unsigned heroWaitSum, heroWaitWorst;
// O item cujo heroi estourou o prazo e ainda nao teve a arte decodificada, e o
// instante em que ele passou a ser desejado. -1 = ninguem atrasado.
static int      heroLateItem = -1;
static unsigned heroLateEm;

// --- EXPANSAO DO CARTAZ FOCADO EM REPOUSO ------------------------------------
//
// `focusedPosterBackdropExpandEnabled` e `...DelaySeconds` ja existiam em
// art/ajustes.txt e em settings.c, mas NADA no desenho os lia — o ajuste estava
// na tela de Ajustes sem efeito nenhum. E o comportamento que o dono chama de
// "o card crescer quando ta parado": o foco pousa num cartaz, e depois de
// alguns segundos ele se abre na arte DEITADA, empurrando os vizinhos.
//
// Guardado por fileira/coluna e nao so o alvo, porque mover o foco tem de
// FECHAR o que estava aberto no mesmo quadro em que abre o relogio do novo.
static int    expRow = -1, expColumn = -1;
static Uint32 expSince = 0;
static float  expOpens = 0.0f;   // 0 fechado, 1 aberto
// THE CARD THAT WAS OPEN closes gradually after the focus leaves it (Roro,
// 1.5.90: leaving an expanded poster was janky; it snapped shut in one frame
// and the row jumped by the whole difference). Its width and the push on the
// cards after it shrink on the same spring the opening uses.
static int    expClosesRow = -1, expClosesCol = -1;
static float  expCloses = 0.0f;
// Opening (or closing) amount of card c of row r this frame.
static float expOf(int r, int c) {
  if (r == expRow && c == expColumn) return expOpens;
  if (r == expClosesRow && c == expClosesCol) return expCloses;
  return 0.0f;
}

// MEDIDO na TCL (1920x1080, com.nuvio.tv), capturando 0,8 s e 7,8 s apos a
// tecla: o card focado vai de 214x320 para 565x320. A ALTURA NAO MUDA e a
// borda ESQUERDA fica parada em x=102 — ele cresce so para a direita e empurra
// os vizinhos. 565/320 = 1,77, ou seja 16:9 na mesma altura.
#define NV_EXP_ASPECT (16.0f / 9.0f)

// Fileira que pode expandir: so a de cartaz EM PE. A de continuar assistindo e
// a de posteres deitados ja mostram a arte larga — nao ha para o que abrir.
static int canExpand(int r) {
  if (r < 0 || r >= nRows) return 0;
  if (rows[r].kind != ROW_NORMAL) return 0;
  return !settings_posters_landscape();
}
// CARDS THAT ARE ALREADY WIDE (Roro, 09/12: "some posters ... are bigger ...
// not expandable ... what about the trailers?"): the editorial rows (16:9
// panoramic, 4:3, collections, services) and landscape posters. They don't
// open; their trailer plays muted inside the card's own frame once the focus
// rests for the expand delay, and CH+ grows it to full screen exactly like an
// expanded poster. Not Continue watching / resume / friends' activity.
static int trailerNoExpand(int r) {
  if (r < 0 || r >= nRows) return 0;
  switch (rows[r].kind) {
    case ROW_HIGHLIGHT: case ROW_HIGHLIGHT_SQUARE:
    case ROW_COLLECTION:  case ROW_SERVICE: return 1;
    case ROW_NORMAL:   return settings_posters_landscape();
    default:               return 0;
  }
}
// The focus has rested on the card for the expand delay (set in the
// expansion clock, home_update). Only meaningful with trailerNoExpand.
static int expWaited;
static Uint32 heroSwapEm = 0;
// APAGAR -> VAZIO -> CORTE SECO. Ver a medida em NV_HERO_FADE_MS.
// `heroLeaves`   alfa da arte que esta SAINDO: 1 no instante da troca, 0 no fim.
// `heroEnters` 0 enquanto a arte nova esta escondida; vira 1 de uma vez, no
//             quadro em que a textura fica pronta E o esvanecimento acabou.
static float heroLeaves   = 0.0f;
static float heroEnters = 1.0f;
// TRAILER NO DESTAQUE (trailer.h; dono, 20/09/2026: "coloca para tocar no
// hero tb"). Com o foco parado no hero e a arte assentada, espera
// NV_TRAILER_HERO_WAIT_MS e troca a arte pelo trailer mudo do titulo, no
// mesmo retangulo. Mover o foco, sair da home ou abrir qualquer coisa por
// cima (app.c diz, por `topo`) volta para a arte. Uma tentativa por titulo
// por parada de foco: o trailer que acabou nao recomeca.
static Uint32 heroTrailerSince = 0;
static int    heroTrailerItem = -1, heroTrailerTried = 0;
static char   heroTrailerImdb[24];
static Uint32 heroTrailerPreparingUntil = 0;
// 0 = ainda sem fonte, 1 = Apple, 2 = YouTube, 3 = falha final. A Apple e o
// YouTube contam como tentativas separadas; um erro de Apple libera exatamente
// uma tentativa de fallback sem voltar a abrir a mesma URL.
static int    heroTrailerSource = 0, heroTrailerAppleFailed = 0;
// TRF_* da fonte aberta (trailer_source.h), so para o log dizer qual desistiu.
static int    heroTrailerWhich = 0;
static float  heroTrailerFade = 0.0f;
static char   heroTrailerYoutubeId[16];
static int heroTrailerHolding(Uint32 now);

static Uint32 heroTrailerDeadlinePrep(Uint32 now) {
  // O limite de 3200 ms resolve a primeira fonte; depois de escolher Apple ou
  // YouTube, cada elemento precisa de sua propria janela para produzir
  // `playing`. Isso evita abrir o fallback ja vencido quando a Apple chega no
  // ultimo instante da janela de resolucao. Com no maximo duas fontes, o teto
  // total continua finito e esta declarado em layout.h.
  return now + NV_TRAILER_HERO_PREPARES_MS;
}

static void loadsDir(const char *dir, char dest[][512], int *n, const char *sub) {
  char path_str[512];
  if (sub) snprintf(path_str, sizeof path_str, "%s/%s", dir, sub);
  else snprintf(path_str, sizeof path_str, "%s", dir);
  DIR *d = opendir(path_str);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < MAX_ART) {
    if (!strstr(e->d_name, ".jpg") && !strstr(e->d_name, ".png")) continue;
    snprintf(dest[*n], 512, "%s/%s", path_str, e->d_name);
    (*n)++;
  }
  closedir(d);
}

// A forma do card sai de DUAS preferencias, e nao do tipo da fileira:
//
//   `modernLandscapePostersEnabled` troca o poster 2:3 (212x322) pelo card
//   deitado 16:9 (318x182.9). MEDIDO no app web com a preferencia ligada.
//
//   `continueWatchingCardStyle` decide a fileira de "Continuar assistindo":
//   "card" e "largo" desenham deitado, "poster" usa o mesmo 2:3 das outras.
// "Largura do item" (posterCardWidthDp) VIRANDO TAMANHO DE VERDADE.
//
// A opcao existia em Ajustes, era gravada e sincronizava com a conta — e nao
// mexia em UM pixel: settings_width_poster_dp() nao tinha NENHUM consumidor no
// app inteiro. So o arredondamento (o ajuste vizinho) era aplicado. Relato do
// @praveencudz no #42: "poster size increases in the settings was not working".
//
// ESCALA RELATIVA, e nao a formula do web. O web calcula a largura a partir do
// dp (`buildModernHomeSizingStyle`: dp * 0,84 * 1,08 * 2), e aplicar isso aqui
// daria 229 px no padrao de fabrica contra os 212 que este app usa — e 212 nao
// e um chute, e a MEDICAO do app web rodando em 1920x1080 (ver NV_CARD_W em
// layout.h). Escalar pelo padrao preserva exatamente o que ja estava medido: em
// 126 dp o fator e 1,0 e nada muda; 200 dp da 1,59x e 72 dp da 0,57x, a mesma
// amplitude que a opcao oferece la.
//
// A ALTURA ACOMPANHA, senao o cartaz deixa de ser 2:3 e a arte distorce.
static float scaleOfSetting(void) {
  int dp = settings_width_poster_dp();
  if (dp < 72 || dp > 200) return 1.0f;    // valor de outra versao: nao mexe
  return (float)dp / 126.0f;               // 126 = o padrao de fabrica
}

static float widthOf(KindRow t) {
  switch (t) {
    case ROW_CONTINUE: return NV_HIGHLIGHT_W;
    // Opção editorial já existente: card panorâmico 16:9.
    case ROW_HIGHLIGHT: return NV_HIGHLIGHT_EDITORIAL_W;
    // Opção adicional da referência: maior e quase quadrada, em 4:3.
    case ROW_HIGHLIGHT_SQUARE: return NV_HIGHLIGHT_SQUARE_W;
    case ROW_COLLECTION: return 480.0f;
    case ROW_SERVICE: return 360.0f;
    case ROW_SOCIAL: return 540.0f;
    case ROW_TOP10: return 212.0f;
    case ROW_RET: return 680.0f;
    // Proporcao inicial enquanto a primeira capa da colecao carrega.
    case ROW_CATALOGS: return 240.0f;
    default:               return scaleOfSetting() *
                             (settings_posters_landscape() ? NV_CARD_LAND_W
                                                          : NV_CARD_W);
  }
}
// Quantos titulos o hero percorre. Vem do catalogo quando existe.
static int nCollectionHero(void) { int n = cat_n(); if (n) return n; return nBd ? nBd : 1; }
// O CONJUNTO DE TITULOS QUE O DESTAQUE PERCORRE.
//
// Tres fontes, escolhidas na folha de fileiras (row_hero_source):
//   ""   os primeiros do catalogo, que e o que a home sempre fez
//   "*"  um sorteio do catalogo
//   ...  a chave de uma fileira: o destaque mostra os titulos dela
//
// GUARDA OS INDICES, e nao um intervalo: a fileira escolhida pode encolher, o
// catalogo pode ser republicado e o sorteio nao e contiguo por definicao. Um
// intervalo sobreviveria a nenhum dos tres.
static int heroSet[HOME_HERO_LIST];
static int heroSetN;
// Assinatura do que a lista depende. Refazer a lista a cada quadro custaria o
// strcmp da preferencia e uma varredura das fileiras; refazer so quando algo
// mudou custa tres comparacoes de inteiro.
static unsigned heroSetRev, heroSetRowRev;
static int heroSetCat, heroSetNRow;

// Sorteio ESTAVEL dentro da sessao: o embaralhamento usa uma semente propria
// que so muda quando a lista e refeita. Sortear a cada quadro daria um destaque
// diferente por quadro; sortear uma vez por arranque e o que "lista aleatoria"
// quer dizer para quem esta no sofa.
static unsigned heroSeed;

// The Continue watching row on the home (its titles, most recent first), or
// NULL when the home has none or it is empty.
static const Row *heroRowCw(void) {
  int i;
  for (i = 0; i < nRows; i++)
    if (rows[i].listContinues == 1 && rows[i].total > 0) return &rows[i];
  return NULL;
}
// Is catalog index `idx` one of the titles in Continue watching? Then the
// highlight offers Resume instead of only opening the page.
static int heroEhResumed(int idx) {
  const Row *cw = heroRowCw();
  int k;
  if (!cw || idx < 0) return 0;
  for (k = 0; k < cw->total; k++) if (cwHome[k] == idx) return 1;
  return 0;
}

static void heroBuildSet(void) {
  const char *source2 = row_hero_source();
  int total = nCollectionHero();
  int i;
  heroSetN = 0;
  // AUTOMATIC = WHAT YOU WERE WATCHING (Roro, 2026-12-05): the big highlight
  // shows the most recent titles of Continue watching, with Resume, instead of
  // the top of some catalog. Same source and order as the row itself, so it
  // follows whatever Settings > Continue watching > Source says. An empty row
  // (new profile, nothing watched) falls back to the catalog below.
  if (!source2[0]) {
    const Row *cw = heroRowCw();
    if (cw) {
      int k;
      for (k = 0; k < cw->total && heroSetN < HOME_HERO_LIST; k++)
        if (cwHome[k] >= 0 && cwHome[k] < cat_n()) heroSet[heroSetN++] = cwHome[k];
      if (heroSetN) return;
    }
  }
  if (source2[0] == '*' && !source2[1]) {
    // Sorteio sem repeticao: embaralha os `total` indices por Fisher-Yates
    // parcial, usando so os HOME_HERO_LIST primeiros passos.
    int n = total < HOME_HERO_LIST ? total : HOME_HERO_LIST;
    static int deck[512];
    int m = total < (int)(sizeof deck / sizeof *deck)
          ? total : (int)(sizeof deck / sizeof *deck);
    unsigned x = heroSeed ? heroSeed : (heroSeed = (unsigned)SDL_GetTicks() | 1u);
    for (i = 0; i < m; i++) deck[i] = i;
    for (i = 0; i < n && i < m; i++) {
      int j;
      x = x * 1103515245u + 12345u;
      j = i + (int)((x >> 16) % (unsigned)(m - i));
      { int t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
      heroSet[heroSetN++] = deck[i];
    }
    return;
  }
  if (source2[0]) {
    // FILEIRA ESCOLHIDA. Nao existir nao apaga a escolha: o addon pode voltar,
    // e ate la o destaque cai no automatico — que e o comportamento de quem
    // nunca escolheu nada, nao um estado de erro.
    for (i = 0; i < nRows; i++) {
      if (strcmp(rows[i].key2, source2)) continue;
      { int k;
        for (k = 0; k < rows[i].n && heroSetN < HOME_HERO_LIST; k++) {
          int idx = rowItemIndex(&rows[i], k);
          if (idx >= 0 && idx < cat_n()) heroSet[heroSetN++] = idx;
        } }
      break;
    }
    if (heroSetN) return;
  }
  for (i = 0; i < total && heroSetN < HOME_HERO_LIST; i++) heroSet[heroSetN++] = i;
}

static void heroSetEnsure(void) {
  unsigned fr = row_revision();
  int cn = cat_n(), nf = nRows;
  // Continue watching can change order (something new was watched) without the
  // catalog size or the rows changing: its first titles enter the signature.
  const Row *cw = heroRowCw();
  unsigned cs = 0;
  if (cw) { int k; cs = (unsigned)cw->total;
    for (k = 0; k < cw->total && k < HOME_HERO_LIST; k++) cs = cs * 31u + (unsigned)cwHome[k]; }
  static unsigned heroSetCw;
  if (heroSetRev && fr == heroSetRowRev && cn == heroSetCat && nf == heroSetNRow &&
      cs == heroSetCw)
    return;
  heroSetRowRev = fr; heroSetCat = cn; heroSetNRow = nf; heroSetCw = cs; heroSetRev = 1;
  heroBuildSet();
}

// Quantos titulos o destaque oferece.
static int heroNList(void) {
  heroSetEnsure();
  return heroSetN;
}

// Posicao do titulo `idx` (indice de catalogo) dentro do conjunto, ou -1.
static int heroPosOf(int idx) {
  int i;
  heroSetEnsure();
  for (i = 0; i < heroSetN; i++) if (heroSet[i] == idx) return i;
  return -1;
}
// O indice de catalogo na posicao `pos`, ou -1.
static int heroIdxEm(int pos) {
  heroSetEnsure();
  return (pos >= 0 && pos < heroSetN) ? heroSet[pos] : -1;
}
// O indice que a seta move. `heroCurrent` so muda quando a arte nova esta pronta
// (ver a troca em drawHero), entao ele NAO serve de ponto de partida para o
// passo seguinte: dois toques rapidos na direita voltariam ao mesmo titulo. A
// intencao mora em `heroWanted`, que muda no toque.
static int heroIntent(void) {
  return heroWanted >= 0 ? heroWanted : heroCurrent;
}

// Arte de um titulo nunca pode ser preenchida por uma posição equivalente de
// outro vetor. O catalogo chega em lotes, e a ordem dos backdrops do pacote não
// tem relação estável com a ordem dos itens da rede. Retornar somente arte que
// pertence ao próprio item deixa o estado sem arte explícito, em vez de trocar
// identidade silenciosamente.
static const char *artOfItem(const CatItem *item, int *ehPoster) {
  if (ehPoster) *ehPoster = 0;
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  if (item->poster[0]) {
    if (ehPoster) *ehPoster = 1;
    return item->poster;
  }
  return NULL;
}

// Um poster é uma boa reserva editorial, mas não deve ser cover-stretched num
// hero 16:9, pois isso corta justamente o rosto e o título. Ele fica contido no
// lado direito, com a mesma vinheta do hero, e o restante da composição segue
// disponível para a cópia do título.
static int drawArtHero(GfxRect r, GfxMode mode, const CatItem *item,
                           const char *path, float alpha) {
  int ehPoster = 0;
  // O `path` GANHA (22/09). Aqui era `item ? artOfItem(item) : path`, e o
  // artOfItem devolve item->backdrop cru: o que art_hero_of_item escolhia
  // (fonte dos Ajustes, still do episodio, `original` da Alta) era pedido ao
  // cache e decodificado, mas o que ia para a tela era sempre o backdrop do
  // catalogo. MEDIDO no tests/heroarte_shot.sh com um printf temporario:
  // artA = nuvio.invalid/arte/tmdb/w1280/tt0468569, tAtu = 41 (textura
  // pronta) e na captura o fundo do metahub. Esta linha e o "a settings de
  // selecionar o source das artes nao ta funcionando" do destaque. A
  // identidade continua garantida: `path` sai de art_by_identity com o
  // MESMO indice de `item`; artOfItem fica para quando nao ha path.
  const char *art_img = (path && path[0]) ? path
                   : item ? artOfItem(item, &ehPoster) : NULL;
  GLuint tex;
  if (item && path && path[0] && item->poster[0] && !strcmp(path, item->poster))
    ehPoster = 1;
  if (!art_img || !art_img[0]) return 0;
  tex = tex_get_hero(art_img);
  if (!tex) return 0;
  if (!ehPoster) snprintf(artHeroView, sizeof artHeroView, "%s", art_img);
  gfx_tex_aspect_current = tex_aspect(art_img);
  if (!ehPoster) {
    gfx_rect(r, tex, mode, 0, 0, 0, 0, 0, 0, 0, alpha);
  } else {
    float ap = gfx_tex_aspect_current > 0.05f ? gfx_tex_aspect_current : (2.0f / 3.0f);
    float h = r.h, w = h * ap, limit = r.w * 0.42f;
    if (w > limit) { w = limit; h = w / ap; }
    GfxRect poster = { r.x + r.w - w, r.y + (r.h - h) * 0.5f, w, h };
    gfx_rect(poster, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_current = 0.0f;
  return 1;
}

// 1.6: a stable, muted hue per title (hash of the name), for cards and the
// hero when there is no art. Saturation and value are kept low on purpose:
// it has to read as "designed", never as a bright error colour.
// Set by the card loop for Continue watching cards, which print their own name.
static int missingNoName;
static void hueTitle(const CatItem *item, float *r, float *g, float *b) {
  art_hue(item ? item->title_text : NULL, r, g, b);
}

// `esperando` separa DUAS COISAS QUE NAO SAO A MESMA, e a diferenca nasceu com
// o teto de NV_HERO_WAIT_MS: passado o prazo o heroi troca sem a arte, e a
// arte esta A CAMINHO — dizer "Arte indisponível" ali seria trocar uma mentira
// (a arte do titulo anterior) por outra (a arte nao existe). Sem o teto so
// havia o caso de arte que de fato nao existe, e por isso a frase era uma so.
static void drawPlaceholderHero(GfxRect r, const CatItem *item, float alpha,
                                   int waiting) {
  if (settings_style16()) {
    // 1.6: no grey slab with a status line. While the art is coming (or if it
    // never comes) the right side stays the background with a faint glow in
    // the title's own tint, and the logo/name on the left carries the hero.
    float cr, cg, cb; hueTitle(item, &cr, &cg, &cb);
    GfxRect light = { r.x + r.w * 0.30f, r.y - r.h * 0.20f, r.w * 0.90f, r.h * 1.30f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, cr, cg, cb, 0.55f * alpha);
    (void)waiting;
    return;
  }
  GfxRect block = { r.x + r.w * 0.58f, r.y + 32.0f,
                    r.w * 0.34f, r.h - 64.0f };
  gfx_color(block, 0.035f, 0.075f, 0.082f, 0.098f, alpha * 0.92f);
  { TxtLine t = txt_line(TXT_COND_HERO_META,
                            waiting ? "Loading artwork…" : "Artwork unavailable",
                            185, 191, 204, 255);
    txt_draw_alpha(t, block.x + 28.0f,
                       block.y + block.h * 0.5f - t.h * 0.5f,
                       alpha); }
  if (item && item->title_text[0]) {
    TxtLine t = txt_line_cut(TXT_COND_CAPTION, item->title_text,
                                 211, 216, 226, 255, block.w - 56.0f);
    txt_draw_alpha(t, block.x + 28.0f,
                       block.y + block.h * 0.5f + 20.0f, alpha * 0.76f);
  }
}

static void drawArtMissing(GfxRect r, float radius, const CatItem *item,
                               float alpha) {
  if (settings_style16()) {
    // 1.6: a DESIGNED card instead of "Artwork unavailable": a deep tint taken
    // from the title (stable per title), a soft light in the corner and the
    // name set large at the bottom left, like a title card.
    art_missing_draw(r, radius, item ? item->title_text : NULL, !missingNoName, alpha);
    return;
  }
  gfx_color(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
          NV_COLOR_SKELETON_B, alpha);
  TxtLine state = txt_line_cut(TXT_COND_CAPTION, "Artwork unavailable",
                                    184, 188, 198, 255, r.w - 32.0f);
  float center = r.y + r.h * 0.5f;
  txt_draw_alpha(state, r.x + (r.w - state.w) * 0.5f,
                     center - state.h * 0.5f - (item && item->title_text[0] ? 8.0f : 0.0f),
                     alpha * 0.9f);
  if (item && item->title_text[0]) {
    TxtLine name_str = txt_line_cut(TXT_MINI, item->title_text,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_draw_alpha(name_str, r.x + (r.w - name_str.w) * 0.5f,
                       center + 12.0f, alpha * 0.78f);
  }
}

// CARD CARREGANDO: a mesma superficie do esqueleto, com a luz passando
// (gfx_skeleton) e so o nome do titulo — sem o aviso de indisponivel, que
// leria como quebrado algo que ainda esta a caminho.
static void drawLoading(GfxRect r, float radius, const CatItem *item) {
  gfx_skeleton(r, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                NV_COLOR_SKELETON_B, 1.0f);
  if (item && item->title_text[0]) {
    TxtLine name_str = txt_line_cut(TXT_MINI, item->title_text,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_draw_alpha(name_str, r.x + (r.w - name_str.w) * 0.5f,
                       r.y + (r.h - name_str.h) * 0.5f, 0.78f);
  }
}

// Escolha de formato para cards. O helper artOfItem acima informa se precisou
// usar poster como fallback; aqui a ordem visual do card continua explicita.
// ARTE DO CARD. A url que o catalogo guarda ja foi dimensionada para ele —
// subir para a versao grande aqui seria baixar 3840 px para desenhar 419.
static const char *art_by_format(const CatItem *item, int landscape) {
  if (!item) return NULL;
  // Deitado e a url guardada (w1280 no TMDB, 1920 no metahub) — o MESMO
  // arquivo que o heroi e o detalhe vao promover (hero_art_url): um download
  // por titulo. O decode escalado (fast_jpeg.c) faz o card custar pouco.
  // A FONTE ESCOLHIDA NOS AJUSTES VALE AQUI TAMBEM (22/09): antes o card lia
  // item->backdrop cru e "Background do hero" nunca chegava nele. Lido a cada
  // quadro, entao trocar o ajuste muda o card na volta a home, sem reiniciar.
  if (landscape) {
    const char *b = hero_art_url_card_source(item, settings_hero_source(),
                                            settings_hero_art_different());
    if (b && !tex_failed(b)) return b;
    if (item->poster[0] && !tex_failed(item->poster)) return item->poster;
    return b ? b : (item->poster[0] ? item->poster : NULL);
  }
  if (item->poster[0] && !tex_failed(item->poster)) return item->poster;
  if (item->backdrop[0] && !tex_failed(item->backdrop)) return item->backdrop;
  return item->poster[0] ? item->poster
                         : (item->backdrop[0] ? item->backdrop : NULL);
}

// ARTE DE TELA CHEIA, que e outra pergunta: o destaque desenha 1920 e por isso
// pede a versao grande da mesma arte (hero_art.h).
//
// EPISODIO PRIMEIRO. Um item de "Continuar assistindo" de serie e um episodio,
// e o still dele e a unica imagem que diz onde a pessoa parou — a arte da serie
// e a mesma para as dez temporadas. Nem todo episodio tem still (o log da TV ja
// mostrou 404), entao a escolha e feita com tex_failed: enquanto nao se sabe,
// pede-se o still; quando o cache diz que ele nao vem, cai na arte do titulo,
// uma vez e sem piscar.
static const char *art_hero_of_item(const CatItem *item) {
  int source2 = settings_hero_source();
  int different = settings_hero_art_different();
  // A ARTE ESCOLHIDA A MAO (#142) VENCE ATE O STILL DO EPISODIO: quem apontou
  // a foto na tela "Trocar arte" quer ve-la no destaque, e o still e regra
  // automatica. Tabela vazia = um retorno NULL, nada mais no quadro.
  { const char *esc = hero_art_url_chosen(item); if (esc) return esc; }
  // Ao escolher uma origem, o usuario esta pedindo a arte do titulo — nao o
  // still automatico do episodio. Automatico mantem o comportamento anterior,
  // inclusive o still de Continuar assistindo. A escolha entre fonte, card e
  // "outra arte" mora em hero_art_url_highlight, que o detalhe tambem usa: os
  // dois tem de concordar, senao abrir o titulo troca a foto.
  if (source2 > 0) return hero_art_url_highlight(item, source2, different);
  const char *ep = hero_art_url_episode(item);
  // STILL PEQUENO NAO VAI AO DESTAQUE (#85, pokazideia: "backdrop pixelado
  // em alguns titulos de Continuar assistindo"). O metahub serve o still no
  // tamanho que a fonte tiver, e para varios episodios isso e 400 px — a
  // 1920 vira mosaico. Abaixo de 900 px de origem, o fundo do titulo.
  if (ep && !tex_failed(ep)) {
    int w = tex_width_source(ep);
    if (w == 0 || w >= 900) return ep;
  }
  return hero_art_url_highlight(item, 0, different);
}

// `cat_item()` faz wrap para telas que percorrem listas circulares. A home nao
// pode usar esse contrato para resolver arte: indice stale vira ausencia, nunca
// outro titulo.
static const CatItem *cat_item_exact(int i) {
  int n = cat_n();
  if (i < 0 || i >= n) return NULL;
  return cat_item(i);
}

// A pasta art/ e acervo de reserva apenas no modo sem catalogo. Quando a rede
// publicou itens, nenhum arquivo generico pode ocupar o lugar de outro titulo.
// `deitado` 2 quer dizer TELA CHEIA (o destaque). 1 e o card deitado.
static const char *art_by_identity(int idx_, int landscape) {
  const CatItem *item = cat_item_exact(idx_);
  const char *art_img = (landscape == 2) ? art_hero_of_item(item)
                                    : art_by_format(item, landscape);
  if (art_img) return art_img;
  if (cat_n() == 0 && idx_ >= 0) {
    if (!landscape && idx_ < nPst) return pst[idx_];
    if (idx_ < nBd) return bd[idx_];
  }
  return NULL;
}

// O card de retomada de uma serie representa um episodio, nao a serie inteira.
// A miniatura e pedida somente quando existe temporada/episodio; um still
// ausente ou que falhou volta para a arte deitada do titulo. Filmes e os demais
// cards continuam com a escolha normal de arte.
static const char *art_resume_of_item(const CatItem *item) {
  if (item && !strcmp(item->kind, "series") &&
      settings_cw_thumb_episode()) {
    // O arco pode ter ID proprio na conta (Lizzie: tmdb:299939 S1E1).
    // A miniatura da ficha desse titulo vence qualquer still montado pelo
    // ID da serie mae; as temporadas da antologia tem imagens diferentes.
    int idx_ = cat_index_by_imdb(item->imdb);
    if (idx_ >= 0)
      for (int i = 0; i < cat_n_episodes(idx_); i++) {
        const CatEp *e = cat_episode(idx_, i);
        if (e && e->season == item->season &&
            e->episode2 == item->episode2 && e->thumb[0] &&
            !tex_failed(e->thumb)) return e->thumb;
      }
    const char *ep = hero_art_url_episode(item);
    if (ep && !tex_failed(ep)) return ep;
  }
  return art_by_format(item, 1);
}

// UM PASSO DO DESTAQUE, pela seta. Anuncia o desejo do mesmo jeito que o
// carrossel automatico: quem efetiva a troca continua sendo o desenho, quando a
// arte estiver pronta (ou quando a espera estourar). Assim o gesto tem a mesma
// resposta visual que a troca sozinha ja tinha, sem um segundo caminho.
static void heroStep(int d) {
  int n = heroNList();
  // O PASSO E NA POSICAO DENTRO DO CONJUNTO, e a arte vem do indice de
  // catalogo que mora nela: com a fonte "fileira escolhida" ou "sorteio" os
  // indices nao sao contiguos, e somar 1 ao indice andaria para um titulo que
  // nao esta na lista — e o contador da tela deixaria de bater com a arte.
  int pos = heroPosOf(heroIntent());
  int target;
  if (pos < 0) pos = 0;
  if (n <= 0) return;
  // LOOPED (Roro, 06/12): right on the last title goes back to 1, left on
  // the first goes to the last.
  target = heroIdxEm(((pos + d) % n + n) % n);
  if (target < 0) return;
  heroLastStep = d < 0 ? -1 : 1;
  heroPending = target;
  // Sem repouso: aqui a pessoa DISSE qual titulo quer. O repouso de
  // NV_HERO_REST_MS existe para o foco que atravessa uma fileira, onde cada
  // passo e caminho e nao destino.
  heroPendingEm = SDL_GetTicks() - NV_HERO_REST_MS;
  if (heroWanted != target) heroWantedEm = SDL_GetTicks();
  heroWanted = target;
  // O carrossel automatico so volta a contar depois do intervalo inteiro: uma
  // troca sozinha logo depois do toque leria como "a TV ignorou o que eu fiz".
  heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
  { const char *hot = art_by_identity(target, 2);
    if (hot) tex_file(hot); }
}

static int focus_can_pressure_long(void) {
  // No destaque ha sempre um titulo do catalogo por tras, entao o menu do
  // cartaz vale ali como vale num card.
  if (focusHero) return cat_item_exact(heroCurrent) != NULL;
  if (focus.row < 0 || focus.row >= nRows) return 0;
  const Row *s = &rows[focus.row];
  if (s->kind == ROW_CATALOGS || s->kind == ROW_SOCIAL ||
      s->kind == ROW_TOP10) return 0;
  if (s->seeAll && focus.column == s->n) return 0;
  return focus.column >= 0 && focus.column < s->n &&
         cat_item_exact(rowItemIndex(s, focus.column)) != NULL;
}

int home_can_options_title(void) { return focus_can_pressure_long(); }


static float heightOf(KindRow t) {
  switch (t) {
    case ROW_CONTINUE: return NV_HIGHLIGHT_H;
    case ROW_HIGHLIGHT: return NV_HIGHLIGHT_EDITORIAL_H;
    case ROW_HIGHLIGHT_SQUARE: return NV_HIGHLIGHT_SQUARE_H;
    case ROW_COLLECTION: return 270.0f;
    case ROW_SERVICE: return 203.0f;
    case ROW_SOCIAL: return 240.0f;
    case ROW_RET: return 178.0f;
    case ROW_TOP10: return 320.0f;
    case ROW_CATALOGS: return 360.0f;
    default:               return scaleOfSetting() *
                             (settings_posters_landscape() ? NV_CARD_LAND_H
                                                          : NV_CARD_H);
  }
}
static int hasLabel(KindRow t) {
  // O rotulo abaixo do poster so existe no poster EM PE. No card deitado o web
  // poe a legenda DENTRO da moldura (.home-poster-landscape-copy) e esconde o
  // bloco de fora (.home-poster-card.is-landscape .home-poster-copy{display:none}).
  return t == ROW_NORMAL && settings_labels_poster()
      && !settings_posters_landscape();
}
// O gap comum é 24px. Cards editoriais grandes precisam de 40px porque crescem
// 6% quando focados e, com o gap menor, quase encostam no vizinho.
static float gapOf(KindRow t) {
  return (t == ROW_HIGHLIGHT || t == ROW_HIGHLIGHT_SQUARE)
       ? NV_CARD_GAP_BIG : NV_CARD_GAP;
}
// Passo vertical entre fileiras. `.home-modern-landscape-posters` aperta o
// `--home-row-gap` de 32 para 24 (components.css:6473) — a fileira deitada e
// mais baixa e o respiro do poster em pe sobraria nela.
static float rowGap(void) {
  return settings_posters_landscape() ? NV_ROW_GAP_LAND : NV_ROW_GAP;
}
// Raio do card, em fracao do menor lado (o SDF do shader e normalizado). Este e
// o UNICO numero do card moderno que sai mesmo de `posterCardCornerRadiusDp`:
// 12dp x 2 = 24px, conferido no app rodando. A largura NAO sai de la (ver a
// nota em settings.h).
// O DIVISOR E A ALTURA, e isto foi conferido no shader, nao deduzido: em
// FS_SDF (gfx.c) o fragmento faz `p = (uv - 0.5) * vec2(asp, 1.0)` e
// `b = vec2(0.5*asp, 0.5) - r`, ou seja a meia-extensao vertical e sempre 0,5 e
// o `r` e medido contra ela. Dividir pelo MENOR LADO, como estava aqui, so
// acerta em retangulo mais largo que alto; num cartaz (retrato) o menor lado e
// a LARGURA, e pedir 24/largura sobre uma altura maior pedia um canto bem mais
// fechado que os 24 px que o comentario dizia garantir. O teto e metade da
// LARGURA medida na mesma escala, senao um retangulo mais largo que alto
// termina com canto reto na horizontal e redondo na vertical.
static float radiusOf(float w, float h) {
  if (h <= 0.0f) return NV_RADIUS_CARD;
  { float r = settings_radius_poster_px() / h;
    float ceiling = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > ceiling)  r = ceiling;
    return r; }
}

// --- Profundidade dos cartoes (`cardDepth*`) ---------------------------------
// O web faz isto com dois pseudo-elementos sobre a arte: um brilho na borda de
// CIMA com opacidade `--card-depth-edge` e uma faixa clara e discreta —
// `--card-depth-sheen` — atravessando a parte alta do cartao. `--card-depth-
// coverage` engorda a banda da borda: `12 + round(18 * coverage)` px
// (layoutPreferences.js:181). Sao os mesmos tres numeros da tela de Ajustes.
// Faixa de informacao do CARD ABERTO — ver a chamada. `esc` e a escala de
// foco do card (as medidas seguem o card, nao a tela).
static void drawTrackIsOpen(const CatItem *ci, int r, float px, float py,
                               float w, float h, float esc, float opens) {
  float pad = 34.0f * esc, ch = 34.0f * esc, gap = 10.0f * esc;
  float cx = px + w - pad, cy = py + h - pad - ch;
  float a = opens;
  int delta = 0, new_one = 0, hasTend;
  { GfxRect veil = { px, py, w, h };
    gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, NV_RADIUS_CARD, 0, 0, 0, 0.72f * opens); }
  // Off by default since 1.5.73 (Settings > Home > Poster focus > Row movement).
  hasTend = settings_trend_row() && (r >= 0 && r < nRows)
          ? tend_delta(rows[r].key2, ci->imdb, &delta, &new_one) : 0;

  // Da direita para a esquerda, cada chip devolve a largura que ocupou.
  // 1. Tendencia.
  if (hasTend && (new_one || delta != 0)) {
    char rot[24];
    float cr, cg, cb;
    TxtLine l;
    // IN WORDS, not an arrow: the condensed caption font has no arrow glyphs,
    // so on the TV "↓ 1" came out as a bare red "1" (Roro, 2026-12-07).
    if (new_one) { settings_accent(&cr, &cg, &cb); snprintf(rot, sizeof rot, "%s", i18n("New in this row")); }
    else if (delta > 0) { cr = 0.30f; cg = 0.78f; cb = 0.45f;
                          snprintf(rot, sizeof rot, i18n("Up %d in this row"), delta); }
    else { cr = 0.90f; cg = 0.36f; cb = 0.36f;
           snprintf(rot, sizeof rot, i18n("Down %d in this row"), -delta); }
    l = txt_line(TXT_COND_CAPTION, rot, 255, 255, 255, 255);
    { float bw = l.w + 22.0f;
      if (cx - bw < px + pad + (ci->logo[0] ? w * 0.34f : 0.0f)) goto noTend;
      cx -= bw;
      gfx_color((GfxRect){ cx, cy, bw, ch }, 0.5f, cr, cg, cb, 0.92f * a);
      { float lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
        int c = lum > 0.55f ? 17 : 255;
        TxtLine lt = txt_line(TXT_COND_CAPTION, rot, c, c, c, 255);
        txt_draw_alpha(lt, cx + 11.0f, cy + (ch - lt.h) * 0.5f, a); }
      cx -= gap; }
  }
noTend:
  // 2. Classificacao etaria.
  if (ci->age_rating[0]) {
    TxtLine l = txt_line(TXT_COND_CAPTION, ci->age_rating, 235, 235, 240, 255);
    float bw = l.w + 22.0f;
    cx -= bw;
    gfx_color((GfxRect){ cx, cy, bw, ch }, 0.22f, 0.13f, 0.14f, 0.16f, 0.94f * a);
    gfx_rect((GfxRect){ cx, cy, bw, ch }, 0, GFX_RING, 0, 0.006f, 0, 0.22f, 1, 1, 1, 0.35f * a);
    txt_draw_alpha(l, cx + 11.0f, cy + (ch - l.h) * 0.5f, a);
    cx -= gap;
  }
  // 3. Ano · temporadas (o `meta` do catalogo, ja formatado).
  if (ci->meta[0]) {
    TxtLine l = txt_line(TXT_COND_CAPTION, ci->meta, 226, 228, 233, 255);
    cx -= l.w;
    txt_draw_alpha(l, cx, cy + (ch - l.h) * 0.5f, 0.95f * a);
    cx -= gap + 4.0f;
  }
  // 3b. IMDb rating of THIS episode (Continue watching / up next), right of the
  // show's: "[IMDb] 9.0  [S6 E6] 8.7". Fetched lazily from IMDb (imdb_ep.h).
  int hasRatingEp = 0;
  if (ci->season > 0 && ci->episode2 > 0 && badge_imdb_visible()) {
    int ne = imdb_ep_rating(ci->imdb, ci->season, ci->episode2);
    if (ne > 0) {
      char et[24];
      float bw, xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
      badge_imdb_ep_tag(et, sizeof et, ci->season, ci->episode2);
      bw = badge_imdb_ep_width(et, ne);
      if (cx - bw >= xMin) {
        cx -= bw;
        badge_imdb_ep(cx, cy + (ch - BADGE_H) * 0.5f, et, ne, 0, a);
        cx -= gap;
        hasRatingEp = 1;
      }
    }
  }
  // 4. IMDb + nota (o selo do heroi, na mesma escala).
  // Sem ID nao ha como atribuir a nota ao IMDb; em itens `tmdb:` a nota pode
  // ser do TMDB e o rotulo amarelo seria enganoso. O restante da faixa segue
  // independente e continua aparecendo quando existe.
  // Episode card: the episode's rating alone (Roro, 2026-12-06).
  int ratingShow = (!badge_imdb_visible() || hasRatingEp) ? 0
               : imdb_ep_rating_item(ci);
  if (ratingShow > 0 && ci->imdb[0] && strncmp(ci->imdb, "tmdb:", 5) != 0) {
    float bw = badge_imdb_width(ratingShow);
    float xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
    float badgeX = cx - bw;
    // O logo ocupa a esquerda da mesma faixa. Se os outros chips consumirem
    // todo o espaço, omitir o par é melhor que atravessar o logo ou o canto
    // arredondado do card.
    if (badgeX >= xMin) {
      cx = badgeX;
      badge_imdb(cx, cy + (ch - BADGE_H) * 0.5f, ratingShow, 0, a);
    }
  }
  // 5. Progresso em andamento: fio na base, dentro do raio do card.
  if (ci->progress > 0 && ci->progress < 90) {
    float fx = px + pad, fw = w - pad * 2, fy = py + h - 12.0f * esc, fh = 4.0f;
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color((GfxRect){ fx, fy, fw, fh }, 0.5f, 1, 1, 1, 0.22f * a);
    gfx_color((GfxRect){ fx, fy, fw * (float)ci->progress / 100.0f, fh }, 0.5f, ar, ag, ab, a);
  }
}

static void drawDepth(GfxRect card, float radius, int onHere) {
  if (!settings_depth() || !onHere) return;
  float border = settings_depth_border();
  float glow = settings_depth_glow();
  float coverage = settings_depth_coverage();
  // OS DOIS SAO DEGRADE, e nao retangulo chapado — foi a queixa do dono:
  // "se ativar o brilho do card ele so coloca uma barra grossa no topo, fica
  // estranho". Era literalmente isso: um branco solido de 12 a 30 px em cima e
  // outro cobrindo 28% da altura, os dois com aresta dura embaixo. A propria
  // nota acima ja dizia que a referencia usa gradiente.
  //
  // O retangulo e desenhado com a ALTURA DO CARD e a rampa corta dentro dele
  // (uPar.x), em vez de um retangulo baixo com raio proprio: assim o realce
  // segue os cantos arredondados do card, que era o outro defeito visivel —
  // a faixa passava reta por cima do canto.
  if (border > 0.001f) {
    float reach = (12.0f + 18.0f * coverage) / (card.h > 1.0f ? card.h : 1.0f);
    gfx_rect(card, 0, GFX_GLOW_TOP, 0, reach, 0, radius,
             1.0f, 1.0f, 1.0f, border * 0.55f);
  }
  if (glow > 0.001f) {
    // O reflexo vai mais fundo e mais fraco: e o `--card-depth-sheen`, uma
    // claridade que desce pela parte alta, nao uma segunda borda.
    gfx_rect(card, 0, GFX_GLOW_TOP, 0, 0.34f, 0, radius,
             1.0f, 1.0f, 1.0f, glow * 0.18f);
  }
}
// ZERO. MEDIDO no app web (sessao logada, perfil do dono): o card em foco tem
// `transform: none`, `scale: none` e o mesmo getBoundingClientRect do card ao
// lado — 212x322 nos dois, mesma linha, mesmo topo. A escala de 9% e o
// levantamento de 8px vinham das tabelas de Top Shelf do tvOS, e nao desta
// interface. Eram eles que faziam o card focado subir 22px e encostar no titulo
// da fileira, que fica 15px acima dos cards (titulo 518..549, cards em 564).
//
// O foco no web se marca por um ANEL de 2px `#f5f5f5` desenhado por dentro e
// por fora da arte (box-shadow inset + outset), com o card mantendo a caixa.
//
// E POR ISSO QUE O CRESCIMENTO VOLTOU AMARRADO AO ANEL, e nao solto: com a
// borda ligada o card mantem a caixa, como na referencia; com a borda
// DESLIGADA o foco perderia a unica marca que tinha, entao quem marca passa a
// ser o tamanho. Pedido do dono: "vamos deixar ele crescer ao focar quando
// tirar o contorno". As duas coisas nunca acontecem juntas.
//
// 6%, e o teto vem da medida que ja estava escrita aqui: o titulo da fileira
// fica 15 px acima dos cards, o crescimento e simetrico em torno do centro, e
// um poster de 322 px sobe metade de 322*0,06 = 9,7 px. Os 9% do tvOS subiam
// 14,5 px e era isso que encostava no titulo.
static float scaleOf(KindRow t) {
  (void)t;
  return settings_border_focus() ? 0.0f : 0.06f;
}
// --- MEDIDA POR FILEIRA, e nao por tipo -------------------------------------
//
// O tipo continua dando a FORMA (proporcao e medida base, tudo medido no app
// web); a fileira acrescenta o fator de tamanho que a pessoa escolheu em
// Ajustes -> Fileiras da Home. Sao duas coisas: mudar a forma troca 2:3 por
// 16:9, mudar o tamanho mantem a proporcao.
//
// O gap NAO entra na escala de proposito. Ele foi dimensionado para caber o
// crescimento do foco (a nota em gapOf), e um respiro que encolhe junto com o
// card faz dois cards grandes se encostarem exatamente quando um deles cresce.
static float scaleRow(int r) {
  float e = (r >= 0 && r < MAX_ROW) ? rows[r].scale : 0.0f;
  return e > 0.05f ? e : 1.0f;
}
static float widthRow(int r) {
  // 680 e a largura da PILHA do Top 10, que nao sai de widthOf: ela e uma
  // fileira de um card so, com o ranking dentro. Estava repetida nos dois
  // lugares que mediam a fileira e agora esta num.
  float w = (r >= 0 && r < MAX_ROW && rows[r].stackN)
          ? 680.0f : widthOf(rows[r].kind);
  if (rows[r].kind == ROW_CATALOGS) {
    if (rows[r].formatCollection == 2) w = 300.0f;
    if (rows[r].formatCollection >= 3) w = 360.0f;
  }
  return w * scaleRow(r);
}
static float heightRow(int r) {
  float h = heightOf(rows[r].kind);
  if (rows[r].kind == ROW_CATALOGS) {
    if (rows[r].formatCollection == 2) h = 300.0f;
    if (rows[r].formatCollection == 3) h = 270.0f;
    if (rows[r].formatCollection == 4) h = 203.0f;
  }
  return h * scaleRow(r);
}
// How far card c of row r is pushed right by an open (or closing) card
// before it. Measured with that card's focus scale: see the card loop.
static float pushesExp(int r, int c, float lw, float artH) {
  float x = 0.0f;
  if (r == expRow && expOpens > 0.0f && c > expColumn) {
    float escF = 1.0f + scaleOf(rows[r].kind) * (*cardFocus(r, expColumn));
    x += (artH * escF * NV_EXP_ASPECT - lw * escF) * expOpens;
  }
  if (r == expClosesRow && expCloses > 0.0f && c > expClosesCol) {
    float escF = 1.0f + scaleOf(rows[r].kind) * (*cardFocus(r, expClosesCol));
    x += (artH * escF * NV_EXP_ASPECT - lw * escF) * expCloses;
  }
  return x;
}
// Altura TOTAL que a fileira ocupa: a arte mais o bloco de rotulo, quando ele
// existe. Sem somar o rotulo aqui, a fileira seguinte sobe por cima do texto —
// foi o mesmo defeito que o titulo de fileira ja tinha tido sobre os cards.
static float heightTotalRow(int r) {
  // An empty Schedule row is its strip only (the message lives there).
  if (rows[r].schedule && rows[r].n < 1) return 0.0f;
  return heightRow(r) + (hasLabel(rows[r].kind) ? NV_POSTER_COPY_H : 0.0f);
}
// THE SCHEDULE ROW'S TIMELINE STRIP sits between the row title and the cards:
// day labels on top, then the axis with one node per card and its time.
#define AG_TRACK_H   74.0f
#define AG_TRACK_AXIS 44.0f   // axis y inside the strip
// 12 like a catalog row (syncRows caps those at 12), then the
// "See all" card that opens the Schedule tab with everything (Roro, 1.5.84:
// 30+ cards was too many).
#define AG_CARDS     12
// Head of row r: title plus, on the Schedule row, the timeline strip.
static float headRow(int r) {
  return NV_LEGACY_ROW_HEAD_H + ((r >= 0 && r < MAX_ROW && rows[r].schedule) ? AG_TRACK_H : 0.0f);
}
static float stepRow(int r)       { return widthRow(r) + gapOf(rows[r].kind); }
static void cardWindow(int r,int n,int *first,int *end_pos) {
  *first=0;*end_pos=n;
  if(rows[r].listContinues) {
    float step=stepRow(r);
    *first=(int)floorf(scrollX[r]/step)-2;
    if(*first<0)*first=0;
    int limit=(int)ceilf((scrollX[r]+NV_SCREEN_W)/step)+2;
    if(*end_pos>limit)*end_pos=limit;
  }
  if(*end_pos>*first+MAX_CARDS)*end_pos=*first+MAX_CARDS;
}

static int formatCoverCollection(float aspect) {
  if (aspect < 0.85f) return 1;  // foto ou cartaz em pe
  if (aspect < 1.25f) return 2;  // arte quase quadrada
  if (aspect < 1.5f) return 3;  // capa 4:3
  return 4;                       // banner 16:9
}

// A conta fornece a URL da capa, mas nao suas dimensoes. O cache descobre a
// proporcao quando termina o primeiro decode; so entao a fileira escolhe sua
// moldura. Todas as pastas de um grupo usam o mesmo estilo de capa, enquanto
// grupos como Diretores e Novidades podem usar estilos diferentes. A decisao
// fica estavel durante a navegacao para a rolagem nao mudar a cada cartaz.
static void updateFormatCollections(void) {
  for (int r = 0; r < nRows; r++) {
    Row *s = &rows[r];
    if (s->kind != ROW_CATALOGS || s->formatCollection) continue;
    // So as capas na janela horizontal costumam estar no cache. Um perfil
    // restaurado na coluna 20 nao tera a capa 0 carregada nesta sessao.
    int first = (int)(scrollX[r] / stepRow(r));
    if (first < 0) first = 0;
    if (first >= s->n) first = s->n - 1;
    int limit = first + 8 < s->n ? first + 8 : s->n;
    for (int c = first; c < limit; c++) {
      const ColFolder *folder = col_folder(s->folders[c]);
      float aspect = folder && folder->cover[0] ? tex_aspect(folder->cover) : 0.0f;
      if (aspect < 0.05f) continue;
      float stepOld = stepRow(r);
      s->formatCollection = formatCoverCollection(aspect);
      // Mantem a coluna visivel se a pessoa ja estava rolando quando a capa
      // chegou; a mola assume a nova largura no proximo quadro.
      scrollX[r] *= stepRow(r) / stepOld;
      velX[r] = 0.0f;
      break;
    }
  }
}

// QUANTO O CARD EM FOCO PASSA DA CAIXA EM REPOUSO, pela DIREITA (#103).
//
// O alvo da rolagem horizontal media o card parado e somava so metade da
// escala de foco. Faltavam as outras duas parcelas, e o sintoma foi o da foto
// do issue: com o foco no fim da fileira o cartao cresce, encosta na borda e e
// cortado — a fileira nao anda o bastante para ele caber INTEIRO.
//
// As tres parcelas, nas mesmas contas que o desenho faz la embaixo:
//
//   ESCALA   lw*(esc-1)/2. Sao os 6% de scaleOf: num cartaz de 322 px, 9,7 px
//            de cada lado. VALE ZERO com a borda de foco ligada — la o foco se
//            marca pelo anel e o card nao cresce (ver scaleOf).
//
//   ABERTURA (w - lw*esc). Com `expandir_poster` o cartao em repouso vira 16:9
//            a partir do centro e, como o vizinho e EMPURRADO, o crescimento e
//            todo para a direita. Num cartaz de 322x483 o aberto mede
//            483*1,06*16/9 = 910 px contra 341 px fechados: 569 px de sobra,
//            CINCO VEZES os 104 px de NV_HOME_SAFE_RIGHT. Era esta a parcela
//            que faltava na foto — o card cortado la esta aberto, nao so
//            crescido.
//
//   ANEL     NV_RING_FOCUS, 4 px POR FORA da arte, e so existe justamente
//            quando a escala vale zero. Com a conta antiga a fileira com borda
//            ligada reservava NADA.
//
// `abre` e o expOpens do quadro (0 fechado, 1 aberto) — entra como parametro em
// vez de ser lido do estatico para esta funcao ficar pura e o teste de layout
// conseguir cobrar o card aberto sem mexer no relogio da expansao.
static float leftoverRightFocus(int r, float opens) {
  float lw  = widthRow(r);
  float esc = 1.0f + scaleOf(rows[r].kind);
  float w   = lw * esc;
  if (opens > 0.0f)
    w += (heightRow(r) * esc * NV_EXP_ASPECT - lw * esc) * opens;
  return (w - lw * esc) * 0.5f + w * 0.5f - lw * 0.5f
       + (settings_border_focus() ? NV_RING_FOCUS : 0.0f);
}

// Alvo da rolagem horizontal da fileira `r` com a coluna `col` em foco, a
// partir da rolagem `atual`. Separada de home_update porque e ELA que o
// #103 errava, e um teste sem janela nao consegue chamar o laco de atualizacao
// inteiro (ele arrasta trailer, sync e SDL atras de si).
static float targetScrollRow(int r, int col, float current, float opens) {
  float step = stepRow(r);
  float left   = (float)col * step;
  float dir   = left + widthRow(r);
  float util  = NV_SCREEN_W - settings_content_x() - NV_HOME_SAFE_RIGHT;
  float slack = leftoverRightFocus(r, opens);
  (void)current;
  // NETFLIX-STYLE ANCHOR (Roro, 1.5.35: moving between cards "isn't as good of
  // an animation as other things"). The row used to scroll only when the focus
  // reached the right edge, so most presses just moved the ring from one still
  // card to the next. Now the focused card always sits in the first slot and
  // the ROW slides one step on every press, with the same 2nd-order spring as
  // before. Near the end of the row it stops sliding once the last card is
  // fully on screen, so the row never scrolls into empty space.
  float target = left - slack;
  { int n = rows[r].n + (rows[r].seeAll ? 1 : 0);
    float end_pos = (float)(n > 0 ? n - 1 : 0) * step + widthRow(r) + slack - util;
    if (end_pos < 0.0f) end_pos = 0.0f;
    if (target > end_pos) target = end_pos; }
  // The focused card (and whatever grows out of it) must still fit.
  if (dir + slack - target > util) target = dir + slack - util;
  if (target < 0) target = 0;
  return target;
}

// RowKind (escolha em Ajustes) -> KindRow (forma que o desenho conhece).
// A traducao vive aqui porque este e o unico arquivo que sabe o que cada forma
// mede; rows.h nao pode incluir home.h sem fechar um ciclo de headers.
static KindRow kindDaChoice(int t) {
  switch (t) {
    case ROW_KIND_POSTER:   return ROW_NORMAL;
    case ROW_KIND_HIGHLIGHT: return ROW_HIGHLIGHT;
    case ROW_KIND_HIGHLIGHT_SQUARE: return ROW_HIGHLIGHT_SQUARE;
    case ROW_KIND_COLLECTION:  return ROW_COLLECTION;
    case ROW_KIND_SERVICE:  return ROW_SERVICE;
    default:                return ROW_TOP10;
  }
}

// --- ONDE A PESSOA ESTAVA NA HOME -------------------------------------------
//
// DENTRO DA SESSAO, e so dentro dela. Ir ao detalhe e voltar, trocar de perfil,
// mexer em Ajustes ou receber mais um catalogo da rede devolve a pessoa a
// coluna e a rolagem em que ela estava; FECHAR O APP nao devolve nada, e as
// fileiras reabrem no primeiro cartaz.
//
// O defeito que isto conserta e o 2, e e o unico que sobrou:
// `columnRemembered[]` MORRIA A CADA REPUBLICACAO. focus_start faz
// `memset(f, 0, sizeof *f)`, e a remontagem so devolvia `fileira` e `coluna`.
// Depois de qualquer republicacao — catalogo da rede chegando (sao ~16 nos
// primeiros segundos), mudanca em Ajustes, fim de reproducao — descer e subir
// de fileira caia na coluna 0 em vez da coluna lembrada. E exatamente o defeito
// que o comentario no topo de focus.h diz que a estrutura existe para evitar.
//
// O QUE FOI EMBORA DAQUI, e por que nao volta (#95): havia um `home-pos.txt`
// que gravava a coluna e a rolagem de CADA fileira e as devolvia no arranque
// seguinte. O relato foi direto — "I would expect the row to start from the
// first tile again after restarting the app" — e nao ha meio-termo util: a
// unica coisa que aquele arquivo carregava era exatamente a coluna que o
// arranque tem de esquecer. Com ele foram tambem a guarda de "leitura pendente"
// espalhada pelo teclado e o relogio de repouso de 1,2 s que existia so para
// nao gravar um arquivo por movimento de D-pad — nao ha mais o que gravar.
//
// NAO ACRESCENTE UM AJUSTE para escolher entre as duas. O issue pede o
// comportamento, nao a opcao, e um interruptor aqui custaria de volta o arquivo
// inteiro (leitura, casamento por conjunto, gravacao em repouso) para servir o
// lado que ninguem pediu.
//
// A CHAVE, NUNCA O INDICE. `columnRemembered[]` e `scrollX[]` sao indexados por
// INDICE de fileira, e o indice nao sobrevive a nada: a ordem sai de
// art/fileiras.txt e de Ajustes, uma fileira nova entra no meio, o limite corta
// o fim. Guardar por indice devolveria a coluna 11 de "Continuar assistindo"
// para dentro de "Oscars 2026". Toda linha aqui e casada por chave.

// Uma fileira, do jeito que a posicao a conhece. `scrollX` em INTEIRO de
// proposito: sub-pixel de rolagem nao e informacao — e o que sobreviveu do
// formato de texto que o arquivo tinha.
typedef struct { char key2[192]; char itemId[64]; char itemKind[8]; int column; int scrollX; } HomePos;

// INSTANTANEO VIVO: tirado no comeco de syncRows, devolvido no fim.
// E o que conserta o defeito acima. static e nao pilha pelo mesmo motivo do
// `arranjo` la embaixo: sao ~6,5 KB e a funcao ja carrega dois vetores desse
// porte. So o fio do desenho toca nisto.
static HomePos posLive[MAX_ROW];
static int     nPosLive;
static char    posLiveFocus[192];
static int     posLiveCol;

static const HomePos *posFind(const HomePos *t, int n, const char *key2) {
  int i;
  if (!key2 || !key2[0]) return NULL;
  for (i = 0; i < n; i++) if (!strcmp(t[i].key2, key2)) return &t[i];
  return NULL;
}

// "Retomar agora" FICA DE FORA de tudo isto. Ela nao vem do catalogo: nasce de
// uma sessao interrompida nesta execucao (resumeIndex e static, nao e
// gravado) e some sozinha. Inclui-la no conjunto gravado faria o casamento
// falhar sempre que a pessoa fechasse o app logo depois de assistir a algo —
// justo a vez em que reabrir no mesmo lugar mais importa.
static int posIgnores(const char *key2) {
  return !key2[0] || !strcmp(key2, "last_session");
}

static void posCapture(void) {
  int r, oldN = nPosLive;
  HomePos old[MAX_ROW];
  char oldFocus[192];
  memcpy(old, posLive, sizeof old);
  snprintf(oldFocus, sizeof oldFocus, "%s", posLiveFocus);
  nPosLive = 0;
  posLiveFocus[0] = 0;
  posLiveCol = 0;
  for (r = 0; r < nRows && nPosLive < MAX_ROW; r++) {
    HomePos *p;
    if (posIgnores(rows[r].key2)) continue;
    p = &posLive[nPosLive++];
    snprintf(p->key2, sizeof p->key2, "%s", rows[r].key2);
    // A coluna do foco e a MAIS NOVA das duas: columnRemembered[r] so e escrita
    // quando o foco SAI da fileira r, entao para a fileira em foco ela esta
    // atrasada de uma travessia inteira.
    p->column  = (r == focus.row) ? focus.column : focus.columnRemembered[r];
    // Para uma fileira que nao esta em foco, o ultimo ID conhecido e mais
    // confiavel que o indice: a publicacao incremental pode ja ter trocado o
    // bloco do catalogo quando este snapshot for capturado.
    { int a, idx = rowItemIndex(&rows[r], p->column);
      const CatItem *it = cat_item(idx);
      p->itemId[0] = p->itemKind[0] = 0;
      for (a = 0; a < oldN; a++)
        if (!strcmp(old[a].key2, p->key2) && old[a].itemId[0]) {
          if (r != focus.row || !strcmp(oldFocus, p->key2)) {
            snprintf(p->itemId, sizeof p->itemId, "%s", old[a].itemId);
            snprintf(p->itemKind, sizeof p->itemKind, "%s", old[a].itemKind);
            break;
          }
        }
      if (!p->itemId[0] && it) {
        snprintf(p->itemId, sizeof p->itemId, "%s", it->imdb);
        snprintf(p->itemKind, sizeof p->itemKind, "%s", it->kind);
      }
    }
    p->scrollX = (int)(scrollX[r] + 0.5f);
  }
  if (focus.row >= 0 && focus.row < nRows
      && !posIgnores(rows[focus.row].key2)) {
    snprintf(posLiveFocus, sizeof posLiveFocus, "%s", rows[focus.row].key2);
    posLiveCol = focus.column;
  }
}

// Devolve o indice que ficou com o foco, ou -1 se a chave gravada nao esta na
// tela — e nesse caso NADA e movido: o foco fica onde focus_start o deixou,
// em (0,0). Posicionar num vizinho por aproximacao seria pior que nao
// restaurar: a pessoa acharia que voltou ao lugar certo.
static int posApplyTable(const HomePos *t, int n,
                            const char *chFocus, int colFocus) {
  int r, found = -1;
  for (r = 0; r < nRows; r++) {
    const HomePos *p = posFind(t, n, rows[r].key2);
    int c;
    if (!p) continue;
    c = p->column;
    // Durante a sessao o item e a identidade primaria: uma resposta
    // incremental pode inserir/remover cards dentro da mesma chave sem
    // deslocar o foco para outro titulo. Coluna continua sendo fallback para
    // o caso de o item ter saído legitimamente do catalogo.
    //
    // COLUNA 0 NAO SEGUE ITEM NENHUM (#95, "It's back" na 1.4.3). Fileira na
    // coluna 0 e fileira que ninguem andou: o lugar dela e o COMECO, qualquer
    // que seja o item que esteja la. Seguir o ID era o defeito: o arranque
    // monta primeiro com o cache (a lista de ontem) e depois com a rede, e o
    // primeiro item de ontem numa lista que reordena todo dia (Top 100,
    // tendencias) esta hoje na coluna 3 ou 4 — a coluna lembrada ia junto, e
    // descer ate a fileira caia no 3o/4o cartaz depois de reabrir o app.
    if (p->itemId[0] && p->column > 0) {
      int q;
      for (q = 0; q < (rows[r].listContinues ? rows[r].total : rows[r].n); q++) {
        int idx = rowItemIndex(&rows[r], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, p->itemId) &&
            !strcmp(it->kind, p->itemKind)) { c = q; break; }
      }
    }
    // A fileira pode ter encolhido entre uma publicacao e outra, ou entre
    // ontem e hoje.
    homeFreeUntil(r,c);
    if (c >= focus.nColumns[r]) c = focus.nColumns[r] - 1;
    if (c < 0) c = 0;
    focus.columnRemembered[r] = c;
    scrollX[r] = (float)p->scrollX;
  }
  if (chFocus && chFocus[0])
    for (r = 0; r < nRows; r++)
      if (!strcmp(rows[r].key2, chFocus)) { found = r; break; }
  if (found >= 0) {
    int c = colFocus;
    const HomePos *pf = posFind(t, n, chFocus);
    // Mesma regra de cima: o foco no primeiro cartaz fica no primeiro cartaz.
    if (pf && pf->itemId[0] && colFocus > 0) {
      int q;
      for (q = 0; q < (rows[found].listContinues ? rows[found].total : rows[found].n); q++) {
        int idx = rowItemIndex(&rows[found], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, pf->itemId) &&
            !strcmp(it->kind, pf->itemKind)) { c = q; break; }
      }
    }
    homeFreeUntil(found,c);
    if (c >= focus.nColumns[found]) c = focus.nColumns[found] - 1;
    if (c < 0) c = 0;
    focus.row = found;
    focus.column  = c;
    focus.columnRemembered[found] = c;
    // `focusHero` NAO E DESLIGADO AQUI. Esta tabela e a da SESSAO, e ela e
    // reaplicada a cada uma das ~16 republicacoes do arranque: apagar o
    // destaque aqui faria a home sair dele sozinha assim que o segundo
    // catalogo chegasse da rede. Nada se perde — `foco` fica onde a tabela o
    // pos, e o primeiro toque para baixo cai la, com a fileira ja rolada.
  }
  return found;
}

static void homeMarkURL(const char *url, float width) {
  if (!url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return;
  tex_cache_mark_larg(NV_CACHE_ART_GROUP_HOME, url, width, 1, 0);
}

static void homeUpdateRefsArt(void) {
  int r, i;
  art_cache_clear_refs_group(NV_CACHE_ART_GROUP_HOME);
  for (r = 0; r < nRows; r++) {
    int limit = rows[r].n < 8 ? rows[r].n : 8;
    float width = widthRow(r);
    for (i = 0; i < limit; i++) {
      int idx = rowItemIndex(&rows[r], i);
      const CatItem *it = cat_item(idx);
      if (!it) continue;
      homeMarkURL(it->poster, width);
      homeMarkURL(it->logo, width * 0.65f);
      homeMarkURL(it->backdrop, width);
    }
  }
  // Pin the actual source selected for the large hero request, which can use a
  // different backdrop URL and resolution from the row card.
  heroSetEnsure();
  for (i = 0; i < heroSetN; i++)
    homeMarkURL(art_by_identity(heroSet[i], 2), NV_SCREEN_W);
  art_cache_stats_request();
}

int home_start(const char *dirArt) {
  extras_load(dirArt);
  col_load(dirArt);
  badges_load(dirArt);
  cat_load(dirArt);
  // O cache da ULTIMA sessao entra por cima do catalogo do pacote, antes de
  // qualquer rede. Se nao existir (primeira execucao) ou for de outra build,
  // segue-se com o do pacote, como sempre foi.
  if (cat_read_cache(dirArt)) {
    // O cache pode ter guardado a fileira antiga com texto do Cinemeta. Os
    // outros catalogos abrem de imediato, mas Continuar assistindo so volta
    // quando os metadados do addon desta conta estiverem prontos.
    for (int r = 0; r < cat_n_rows(); r++) {
      const CatRow *f = cat_row(r);
      if (f && !strcmp(f->key2, "continue_watching")) {
        cat_swap_resume(NULL, 0);
        break;
      }
    }
    milestone("catalogo do cache na tela");
  }
  loadsDir(dirArt, bd, &nBd, NULL);
  loadsDir(dirArt, pst, &nPst, "poster");
  if (!nBd) { printf("home: no backdrop in %s\n", dirArt); return 0; }
  if (!nPst) { printf("home: no portrait posters, Top 10 will use backdrop\n"); }

  // A HOME ABRE NO DESTAQUE. Era aqui que morava a nota dizendo que o hero e
  // informativo e que a navegacao comeca na primeira fileira — deixou de ser
  // verdade: ele recebe foco, anda para o lado e tem botao. A fileira 0
  // continua sendo o primeiro degrau ABAIXO dele, e posApplyTable desliga
  // este estado quando ha posicao de ontem para restaurar.
  focusHero = 1;
  int cols[MAX_ROW];
  for (int i = 0; i < nRows; i++)
    cols[i] = rows[i].n + (rows[i].seeAll ? 1 : 0);
  focus_start(&focus, nRows, cols);
  // NADA E LIDO DO DISCO AQUI (#95). A home abre no destaque e cada fileira
  // abre no primeiro cartaz; o que a sessao lembra nasce em posCapture, na
  // primeira remontagem.
  heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
  printf("home: %d backdrops, %d posters, %d rows\n", nBd, nPst, nRows);
  return 1;
}

static int posterFullEvent(const SDL_Event *e);
// STARTUP HOLD (Roro, 1.5.84): Continue watching and the Schedule row fill in
// a few seconds after launch (Trakt sync, the agenda lookups), and a quick
// Down landed on whatever had loaded so far. So on the FIRST Home of the run
// the rows wait, hero visible and a quiet "Loading" where they go, until
// both are ready — at most NV_HOLDS_MAX_MS. Once released it never holds
// again in this run.
#define NV_HOLDS_MAX_MS 8000u
static int homeFreed;
static int homeHolding(Uint32 now) {
  static Uint32 since;
  int cwOk, agOk;
  if (homeFreed) return 0;
  if (!since) since = now ? now : 1u;
  cwOk = !settings_cw_on() ||
         desc_resume_ready(profiles_active(), addons_version());
  agOk = row_hidden(ROW_SCHEDULE_KEY) || !row_on_local(ROW_SCHEDULE_KEY) ||
         (cwOk && !schedule_updating() && schedule_pending() == 0);
  if ((cwOk && agOk) || now - since >= NV_HOLDS_MAX_MS) {
    homeFreed = 1;
    printf("[home] rows released after %u ms (cw %s, schedule %s)\n",
           now - since, cwOk ? "ready" : "late", agOk ? "ready" : "late");
    fflush(stdout);
    return 0;
  }
  return 1;
}

static Uint32 messagePosterEm;   // YELLOW toggle pill (home_draw_message)
static void posterDisable(void);
void home_event(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { quit = 1; return; }
  // Held rows: Down from the spotlight waits with them.
  if (!homeFreed && e->type == SDL_KEYDOWN && focusHero &&
      e->key.keysym.sym == SDLK_DOWN && homeHolding(SDL_GetTicks())) return;
  // TRAILER KEYS (Roro, 07/12). On a playing poster: CH+ full screen, CH- sound.
  // On the hero: CH+ / CH- / GREEN sound. None of those keys means anything
  // else on the Home, so taking them here costs nothing.
  if (posterFullEvent(e)) return;
  if (trailer_is_open() && !trailer_full() && trailer_key_sound(e)) return;
  // YELLOW (or T on a keyboard): poster trailers on/off right here (Roro,
  // 09/12). Not RED: RED opens the log panel app-wide (log.c), which is
  // what Roro's 1.6.4 log shows the key doing. Only when posters expand at
  // all; the setting itself stays in Settings.
  if (e->type == SDL_KEYDOWN && !e->key.repeat && settings_expand_poster() &&
      (e->key.keysym.scancode == NV_SCANCODE_YELLOW || e->key.keysym.sym == SDLK_t)) {
    int on = !settings_trailer_poster();
    settings_set_trailer_poster(on);
    if (!on) posterDisable();
    messagePosterEm = SDL_GetTicks(); if (!messagePosterEm) messagePosterEm = 1;
    return;
  }

  // SEGURAR O OK ABRE O MENU DO CARTAZ.
  //
  // O tempo so e conhecido quando a tecla SOBE, entao o KEYUP tem de ser visto
  // — e ele era descartado logo abaixo, junto com todo evento que nao fosse
  // KEYDOWN. A tela de titulo ja usa esta mesma medida (NV_HOLD_MS) para
  // separar "Reproduzir" de "escolher fonte".
  { SDL_Keycode kk = e->key.keysym.sym;
    int ehOk = (kk == SDLK_RETURN || kk == SDLK_KP_ENTER || kk == SDLK_SPACE);
    if (e->type == SDL_KEYDOWN && ehOk) {
      if (!okPressing) {
        okPressing = 1;
        okLongFired = 0;
        okConsumeRelease = 0;
        okSince = SDL_GetTicks();
      }
      return;
    } else if (e->type == SDL_KEYUP && ehOk) {
      // SOLTAR SEM TER PRESSIONADO AQUI NAO E CLIQUE — a mesma guarda que
      // detail.c ja tem, e que faltava nesta tela.
      //
      // A barra lateral decide no KEYDOWN (menu.c: choose()) e se fecha ali
      // mesmo. O KEYUP do MESMO toque chega quando menu_is_open() ja e 0, e o
      // roteador de app.c entao o entrega a home — que abria o card em foco.
      // Escolhendo "Trocar de usuário" no rodape o efeito era o do issue #8: o
      // app ia para a tela de perfis e, ao voltar para a home, o pedido de
      // abrir que ficou pendente disparava e "abria um filme aleatorio de
      // Continuar assistindo". Vale para todo item da barra, e o mesmo para o
      // OK que fecha qualquer folha desenhada acima da home.
      if (!okPressing) { okSince = 0; okHold = 0.0f; return; }
      if (okConsumeRelease) {
        okConsumeRelease = 0;
        okSince = 0;
        okPressing = 0;
        okHold = 0.0f;
        return;
      }
      Uint32 dur = okSince ? SDL_GetTicks() - okSince : 0;
      // O DESTAQUE RESPONDE AO OK ANTES DAS FILEIRAS. Toque curto abre a pagina
      // do titulo; segurar abre o menu do cartaz, como em qualquer card.
      if (focusHero) {
        okSince = 0; okPressing = 0; okLongFired = 0; okHold = 0.0f;
        if (dur >= NV_HOLD_MS) ctx_open(heroCurrent);
        else if (heroEhResumed(heroCurrent)) requestPlay = 1;   // the button says Resume
        else requestOpen = 1;
        return;
      }
      int noSeeAll = (focus.row >= 0 && focus.row < nRows &&
                       rows[focus.row].seeAll &&
                       focus.column == rows[focus.row].n);
      okSince = 0;
      okPressing = 0;
      okLongFired = 0;
      okHold = 0.0f;
      if (focus.row < 0 || focus.row >= nRows) return;
      if(rows[focus.row].kind==ROW_TOP10 && rows[focus.row].stackN) {
        Row *s=&rows[focus.row];
        s->n=s->stackN<10?s->stackN:10;
        s->stackN=0;s->seeAll=1;
        focus.column=0;focus.columnRemembered[focus.row]=0;
        focus.nColumns[focus.row]=s->n+1;
        return;
      }
      if(rows[focus.row].kind==ROW_SOCIAL && rows[focus.row].ini<0) {
        requestSocial=1;return;
      }
      if(rows[focus.row].kind==ROW_SOCIAL) {
        const CatItem *ci=cat_item_exact(rowItemIndex(&rows[focus.row], focus.column));
        if(ci){personSocial=*ci;requestPersonSocial=1;}return;
      }
      if (rows[focus.row].kind == ROW_CATALOGS) {
        if (focus.column >= 0 && focus.column < rows[focus.row].n) {
          see_all_collection(col_folder(rows[focus.row].folders[focus.column]));
        }
      } else if (noSeeAll) {
        if (rows[focus.row].schedule) {
          requestSchedule = 1;
        } else if (rowEhChannel(&rows[focus.row])) {
          requestGuide = 1; guideId[0] = 0;
        } else {
          see_all_open(rows[focus.row].base, rows[focus.row].catKind,
                        rows[focus.row].catId, rows[focus.row].title_text);
        }
      } else if (dur >= NV_HOLD_MS) {
        if (rows[focus.row].kind == ROW_RET) ctx_mark_resumed();
        ctx_open(rowItemIndex(&rows[focus.row], focus.column));
      } else if (rowEhChannel(&rows[focus.row])) {
        // OK num cartao de canal abre o guia focado nele — o canal nao tem
        // pagina de detalhe que ajude: nao ha episodios, elenco ou "sobre".
        const CatItem *ci = cat_item_exact(rowItemIndex(&rows[focus.row], focus.column));
        requestGuide = 1;
        snprintf(guideId, sizeof guideId, "%s", ci ? ci->imdb : "");
      } else {
        // OK num card da retomada TOCA de onde parou quando o ajuste pede
        // (issue #93): openTitle seguido de detail_request_play cai no
        // mesmo caminho do botao Reproduzir. Com o estilo "poster" a fileira
        // de CW vira ROW_NORMAL, entao a CHAVE e o que a identifica; a
        // "Retomar agora" (ROW_RET) sempre responde assim, porque o
        // card dela ja e um convite a tocar. Segurar OK continua abrindo o
        // menu — o ramo NV_HOLD_MS acima nem chega aqui.
        const Row *fl = &rows[focus.row];
        // "Proximos episodios" (issue #127) NAO toca: o episodio ainda nao foi
        // ao ar, e nenhum addon tem fonte para ele. OK abre a pagina.
        if (settings_cw_ok_plays() && strcmp(fl->key2, "upcoming_section") &&
            (fl->kind == ROW_CONTINUE || fl->kind == ROW_RET ||
             !strcmp(fl->key2, "continue_watching")))
          requestPlay = 1;
        else
          requestOpen = 1;
      }
      return;
    } }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
#ifdef __APPLE__
  // Rodando no Mac, o Back na home NAO fecha: fechar a janela no meio de um
  // teste custa recompilar e reabrir. No aparelho ele sai do app, como deve.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) return;
  if (k == SDLK_q) { quit = 1; return; }
#else
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) {
    // UM TOQUE NAO FECHA O APLICATIVO.
    //
    // O relato: "na home, se apertar voltar, na LG ele fecha o aplicativo e no
    // Tizen ele trava". Fechava mesmo — era `sair = 1` direto, no primeiro
    // toque, sem aviso nenhum. Numa TV o Voltar e a tecla mais usada para
    // desfazer, e perder a sessao inteira por um toque a mais e o pior
    // desfecho possivel de um gesto de correcao.
    //
    // DOIS DEGRAUS, que e o que as outras telas do aparelho fazem:
    //   1. Fora do canto superior esquerdo, Voltar SOBE ate ele. E o gesto de
    //      "voltar um nivel" que o dono ja espera, e cobre o caso mais comum
    //      (estava no meio da home e queria voltar ao topo).
    //   2. Ja no canto, o primeiro Voltar so PERGUNTA, por 3 s. So o segundo
    //      dentro da janela sai.
    if (!focusHero) {
      // O canto superior esquerdo passou a ser o DESTAQUE: subir ate a fileira
      // 0 e parar ali deixaria um degrau invisivel entre "o topo" e "o topo de
      // verdade", e o segundo Voltar fecharia o app com a pessoa achando que
      // ainda tinha para onde subir.
      focusHero = 1;
      focus.row = 0;
      focus.column = 0;
      focus.columnRemembered[0] = 0;
      quitAskedEm = 0;
      return;
    }
    if (!quitAskedEm || SDL_GetTicks() - quitAskedEm > HOME_QUIT_MS) {
      quitAskedEm = SDL_GetTicks();
      return;
    }
    quit = 1;
    return;
  }
#endif
  // O OK NAO AGE MAIS NO KEYDOWN. Abrir o titulo ali tornava o "segurar"
  // impossivel: quando a tecla subia, o detalhe ja estava aberto ha meio
  // segundo. Toda a decisao — abrir, "Ver tudo" ou menu do cartaz — mora no
  // KEYUP acima, que e o unico ponto que conhece a DURACAO.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;
  heroUltKey = SDL_GetTicks();
  // O DESTAQUE E UM DEGRAU ACIMA DA FILEIRA 0, e nao uma fileira do vetor: as
  // setas dele sao tratadas aqui e nao chegam ao focus_move.
  if (focusHero) {
    if (k == SDLK_RIGHT) { heroStep(1); return; }
    if (k == SDLK_LEFT) {
      heroStep(-1); return;
    }
    // DOWN FROM THE HIGHLIGHT IS ALWAYS ROW 0. The session table above can
    // leave `foco` on a later row while the highlight has the focus (at launch
    // Continue watching arrives after the first catalogs and pushes them down),
    // and Down then skipped Continue watching (Roro, 2026-12-06).
    if (k == SDLK_DOWN) {
      focusHero = 0;
      if (nRows > 0) {
        int c = focus.columnRemembered[0];
        // THE CARD THE SPOTLIGHT WAS SHOWING, when row 0 has it (Roro,
        // 2026-12-07: spotlight on 4/6, Down lands on that same title in
        // Continue watching, not on the card last focused there).
        const CatItem *h = cat_item_exact(heroCurrent);
        if (h && h->imdb[0]) {
          int n = rows[0].listContinues ? rows[0].total : rows[0].n;
          for (int q = 0; q < n && q < focus.nColumns[0]; q++) {
            int ix = rowItemIndex(&rows[0], q);
            const CatItem *ci = ix == heroCurrent ? h : cat_item_exact(ix);
            if (ci && !strcmp(ci->imdb, h->imdb)) { c = q; homeFreeUntil(0, q + 1); break; }
          }
        }
        if (c >= focus.nColumns[0]) c = focus.nColumns[0] - 1;
        if (c < 0) c = 0;
        focus.row = 0; focus.column = c; focus.columnRemembered[0] = c;
      }
      return;
    }
    if (k == SDLK_UP) { requestMenu = 1; return; }
  } else if (k == SDLK_UP && focus.row == 0) {
    focusHero = 1;
    return;
  }
  if (k == SDLK_RIGHT) {
    // O `&&` aqui era um curto-circuito com efeito colateral: escrito como
    // `if (fileira == 0 && !focus_move(...))`, o focus_move so era chamado
    // NO HERO — em qualquer outra fileira a seta direita nao movia nada. Mover
    // primeiro, decidir depois.
    homeFreeUntil(focus.row,focus.column+1);
    (void)focus_move(&focus, 1, 0);
  } else if (k == SDLK_LEFT) {
    // No primeiro titulo da fileira, esquerda abre a navegacao superior.
    if (focus.column == 0) { requestMenu = 1; return; }
    focus_move(&focus, -1, 0);
  }
  else if (k == SDLK_DOWN)  focus_move(&focus, 0, 1);
  else if (k == SDLK_UP)    focus_move(&focus, 0, -1);
}

// Reconstroi a lista a partir do catalogo. Chamada a cada quadro porque a
// descoberta roda noutro fio e pode trocar o catalogo a qualquer momento; sai
// cedo quando nada mudou, entao custa uma comparacao de inteiro.
static int rowsApplied = -1;
// Assinatura das preferencias que MUDAM a lista de fileiras. Sem isto, desligar
// "Continuar assistindo" em Ajustes so valia depois que a rede trocasse o
// catalogo — a comparacao de `nCat` saia cedo e a fileira continuava na tela.
static int prefsApplied = -1;
static int signaturePrefs(void) {
  return (settings_cw_on() ? 1 : 0)
       | (settings_cw_style() << 1)
       | (settings_posters_landscape() ? 8 : 0)
       | (settings_labels_poster() ? 16 : 0)
       // A Ordenacao (issue #127): "Separar futuros" parte a fileira em duas
       // sem a descoberta publicar nada novo quando a lista ja e a mesma.
       | (settings_cw_order() << 5);
}

// OS CARDS FUTUROS DE "CONTINUAR ASSISTINDO" com a Ordenacao em "Separar
// futuros" (issue #127, ver cw_order.h): indices no catalogo, na ordem da
// fileira (a montagem ja os pos pela estreia). Separados no laco das fileiras
// e reinseridos como "upcoming_section" logo abaixo da retomada DEPOIS do
// arranjo por row_merge: a fileira nao e do catalogo nem da conta, e sim uma
// metade da retomada — registra-la em rows.c a poria no fim da home (chave
// nova vai para o fim) e deixaria a pessoa separa-la da outra metade.
// --- SCHEDULE ROW ------------------------------------------------------------
// The Agenda's followed series (schedule.c), flipped into a Home row: the next
// episode of each, in airing order, as poster cards under a timeline strip.
// Reads only what schedule_build already built (app.c refreshes it every 30 min
// on the Home): no request of its own.
//
// THE DAY: with Trakt's instant, the TV's local day and time of that instant;
// without it, the Agenda's calendar date and no time. An instant more than a
// day away from the date belongs to another episode and is ignored.
static int scheduleDayLocal(long long inst, char *day, size_t size, int *minutes) {
  time_t t = (time_t)inst;
  struct tm lt;
  if (inst <= 0 || !localtime_r(&t, &lt)) return 0;
  snprintf(day, size, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
  if (minutes) *minutes = lt.tm_hour * 60 + lt.tm_min;
  return 1;
}

static int scheduleBuildRow(Row *v) {
  typedef struct { const AgItem *it; long long order, inst; char day[12]; int idx; } AgEnt;
  static AgEnt e[AG_MAX];
  static CatItem new_ones[AG_CARDS];
  int i, j, n = 0, nNew = 0, q;
  int idxNew[AG_CARDS], whichNew[AG_CARDS];
  memset(v, 0, sizeof *v);
  snprintf(v->key2, sizeof v->key2, "%s", ROW_SCHEDULE_KEY);
  snprintf(v->title_text, sizeof v->title_text, "Schedule");
  snprintf(v->catKind, sizeof v->catKind, "series");
  v->kind = ROW_NORMAL;
  v->schedule = 1;
  // Switched off: nothing to build, and no catalog appends for a hidden row.
  if (row_hidden(ROW_SCHEDULE_KEY) || !row_on_local(ROW_SCHEDULE_KEY)) return 0;
  for (i = 0; i < schedule_n() && n < AG_MAX; i++) {
    const AgItem *it = schedule_list(i);
    AgEnt *x = &e[n];
    int d, min = -1;
    // THE SAME LIST AS THE SCHEDULE TAB (Roro, 1.5.79: the row showed one
    // show, the tab many). Every followed series goes in: dated ones on the
    // timeline in airing order, then the ones with no date announced, in the
    // tab's own order (status, then title) under one "No date" marker.
    if (!it || !it->imdb[0]) continue;
    x->inst = 0; x->day[0] = 0;
    d = AG_NO_DATA;
    if (it->dataNext[0]) {
      if (scheduleDayLocal(it->premiere, x->day, sizeof x->day, &min)) {
        int dd = schedule_days(x->day) - schedule_days(it->dataNext);
        if (dd < -1 || dd > 1) { x->day[0] = 0; min = -1; }
        else x->inst = it->premiere;
      }
      if (!x->day[0]) snprintf(x->day, sizeof x->day, "%s", it->dataNext);
      d = schedule_days(x->day);
    }
    if (d == AG_NO_DATA || d < 0) {
      // A date that already passed is not "next": like the tab, the
      // series falls into the no-date group.
      x->day[0] = 0; x->inst = 0;
      x->order = 1000000000LL + i;
    } else {
      // Within a day: timed episodes in time order, the untimed after them.
      x->order = (long long)d * 2000 + (min >= 0 ? min : 1500);
    }
    x->it = it;
    n++;
  }
  // Insertion sort by airing order, then title (a few dozen at most).
  for (i = 1; i < n; i++) {
    AgEnt k = e[i];
    for (j = i - 1; j >= 0 && (e[j].order > k.order ||
         (e[j].order == k.order && strcmp(e[j].it->title_text, k.it->title_text) > 0)); j--)
      e[j + 1] = e[j];
    e[j + 1] = k;
  }
  if (n > AG_CARDS) n = AG_CARDS;
  // A followed series the catalog does not have (it came from progress or a
  // reminder) enters it at the end, as "More like this" titles do, so the card
  // opens its title page like any other.
  for (i = 0; i < n; i++) {
    e[i].idx = cat_index_by_imdb(e[i].it->imdb);
    if (e[i].idx < 0 && nNew < AG_CARDS) {
      CatItem *c = &new_ones[nNew];
      memset(c, 0, sizeof *c);
      snprintf(c->imdb, sizeof c->imdb, "%s", e[i].it->imdb);
      snprintf(c->kind, sizeof c->kind, "%s", e[i].it->movie ? "movie" : "series");
      snprintf(c->title_text, sizeof c->title_text, "%s", e[i].it->title_text);
      snprintf(c->poster, sizeof c->poster, "%s", e[i].it->poster);
      snprintf(c->genre_name, sizeof c->genre_name, "%s", e[i].it->genre_name);
      snprintf(c->synopsis, sizeof c->synopsis, "%s", e[i].it->synopsis);
      whichNew[nNew++] = i;
    }
  }
  if (nNew) {
    q = cat_append_batch(new_ones, nNew, idxNew);
    for (j = 0; j < q; j++) e[whichNew[j]].idx = idxNew[j];
  }
  for (i = 0, q = 0; i < n && q < MAX_CARDS - 1; i++) {
    if (e[i].idx < 0) continue;
    v->items[q] = e[i].idx;
    snprintf(v->agDay[q], sizeof v->agDay[q], "%s", e[i].day);
    v->agInst[q] = e[i].inst;
    v->agT[q] = (short)e[i].it->season;
    v->agE[q] = (short)e[i].it->episode2;
    v->agSit[q] = (signed char)e[i].it->status;
    v->agMovie[q] = (signed char)e[i].it->movie;
    v->agLanc[q] = (signed char)e[i].it->lanc;
    if (!e[i].day[0]) v->agT[q] = v->agE[q] = 0;
    q++;
  }
  v->usesItems = 1;
  v->n = q;
  // More followed series than fit: the See all card goes to the Schedule tab.
  v->seeAll = q > 0 && schedule_n() > q;
  return q;
}

static void syncRows(void) {
  int nCat = cat_n_rows(), r, dest = 0;
  int sign = signaturePrefs();
  static unsigned lastRevision;
  // GUARDA CURTO POR CONTADORES, antes do hash das fileiras. O hash FNV sobre
  // todas as chaves/titulos/ini/n de cada CatRow e o guarda de seguranca
  // (logo abaixo) e continua existindo — este so evita computa-lo quando nenhum
  // dos contadores relevantes mudou desde a ultima montagem. Cada contador e
  // um inteiro lido sob mutex barato (row_revision, row_limit, col_revision) ou
  // direto (cat_revision); cat_revision e bumpado em cat_set_all,
  // cat_swap_resume E cat_republish_rows, cobrindo todo caminho
  // que troca fils[].
  static unsigned ultCatRev, ultRowRev, ultColRev, ultRowLim, ultCwoRev;
  unsigned catRev = cat_revision(), rowRev = row_revision();
  int rowLim = row_limit();
  unsigned colRev = col_revision();
  // cwo_revision tambem: o conjunto de futuros pode mudar sem o catalogo mudar
  // (a mesma lista publicada, so a divisao outra), e o hash abaixo ja o pesa.
  unsigned cwoRev = cwo_revision();
  // The Schedule row is built from the Agenda list, which moves on its own.
  static unsigned ultAgRev;
  unsigned agRev = schedule_list_revision();
  if (nCat == rowsApplied && sign == prefsApplied &&
      catRev == ultCatRev && rowRev == ultRowRev &&
      colRev == ultColRev && rowLim == ultRowLim && cwoRev == ultCwoRev &&
      agRev == ultAgRev &&
      resumeApplied == resumeRev &&
      ultCatRev) {   // ultCatRev=0: primeira chamada, cai no hash
    ultRowRev = rowRev; ultColRev = colRev; ultRowLim = (unsigned)rowLim;
    return;
  }
  ultCatRev = catRev; ultRowRev = rowRev; ultColRev = colRev; ultRowLim = (unsigned)rowLim;
  ultCwoRev = cwoRev;
  ultAgRev = agRev;
  unsigned revision = 2166136261u;
  revision = (revision ^ agRev) * 16777619u;
  // A escolha LOCAL de fileiras entra na mesma assinatura do catalogo: ordem,
  // liga/desliga, forma, tamanho e limite mudam a lista tanto quanto uma
  // fileira nova da rede. Sem isto, sair de Ajustes deixaria a home igual ate a
  // proxima publicacao da descoberta — que e o defeito que a assinatura de
  // preferencias logo acima existe para nao repetir. Duas chamadas por quadro,
  // nao uma varredura: row_revision e row_limit leem um inteiro sob mutex.
  revision = (revision ^ rowRev) * 16777619u;
  revision = (revision ^ (unsigned)rowLim) * 16777619u;
  // AS COLECOES ENTRAM NA ASSINATURA. Sem este termo a home so remontava quando
  // uma fileira de CATALOGO mudava — e as colecoes da conta chegam depois de o
  // catalogo ja ter se acomodado (sync.c chama col_set_json e so entao pede
  // a remontagem). Resultado: as pastas existiam em memoria e nao entravam na
  // tela ate alguma outra coisa mexer no catalogo.
  //
  // Era isso que o relator do #30 contornava desligando e religando uma fileira
  // em Ajustes: aquilo bumpa row_revision(), a assinatura muda, a home remonta e
  // a colecao aparece. Fechar e reabrir voltava ao mesmo lugar.
  revision = (revision ^ colRev) * 16777619u;
  // Quem a montagem publicou como futuro (issue #127): so pesa em "Separar
  // futuros", mas e um inteiro — mais barato perguntar sempre que ramificar.
  revision = (revision ^ cwo_revision()) * 16777619u;
  for (r = 0; r < nCat; r++) {
    const CatRow *cf = cat_row(r);
    if (!cf) break;
    for (const unsigned char *s = (const unsigned char *)cf->key2; *s; s++)
      revision = (revision ^ *s) * 16777619u;
    for (const unsigned char *s = (const unsigned char *)cf->title_text; *s; s++)
      revision = (revision ^ *s) * 16777619u;
    revision = (revision ^ (unsigned)cf->ini) * 16777619u;
    revision = (revision ^ (unsigned)cf->n) * 16777619u;
    // A fileira pode manter a mesma chave/janela enquanto o feed incremental
    // insere ou substitui itens. A identidade exibida tambem participa da
    // revisao para que o foco seja remapeado pelo ID, e nao pela coluna velha.
    for (int ci = 0; ci < cf->n; ci++) {
      const CatItem *it = cat_item(cf->ini + ci);
      if (it) for (const unsigned char *s = (const unsigned char *)it->imdb; *s; s++)
        revision = (revision ^ *s) * 16777619u;
    }
  }
  if (nCat < 1 || (nCat == rowsApplied && sign == prefsApplied
      && revision == lastRevision && resumeApplied == resumeRev)) return;
  // Guardar o estado por chave: inserir o hub não deve transferir a rolagem
  // horizontal de uma fileira para outra.
  //
  // TIRADO ANTES do laco abaixo, que sobrescreve fileiras[]: depois dele nao ha
  // mais como saber em que fileira o foco estava. posCapture leva a chave do
  // foco, a coluna, o `columnRemembered[]` INTEIRO e os scrollX — antes daqui
  // saiam so a chave do foco, a coluna e os scrollX, e era a ausencia do
  // columnRemembered que fazia a memoria de coluna morrer a cada republicacao.
  posCapture();
  Row old[MAX_ROW];
  int nOld = nRows;
  memcpy(old, rows, sizeof old);
  int hasHighlight = 0;
  int highlightIndex = -1;
  nNextHome = 0;
  for (r = 0; r < nCat && dest < MAX_ROW - 1; r++) {
    const CatRow *cf = cat_row(r);
    if (!cf) break;
    // `continueWatchingEnabled: false` tira a fileira da home inteira — nao a
    // esvazia, tira. E o que renderModernHomeLayout faz quando
    // computeContinueWatchingRenderState devolve a fileira desligada.
    if (!strcmp(cf->key2, "continue_watching") && !settings_cw_on()) continue;
    // A fileira de amigos foi removida da Home. Um snapshot antigo ainda pode
    // conter a chave ate a proxima montagem do catalogo.
    if (!strcmp(cf->key2, "social_activity")) continue;
    // A fileira pode ser republicada depois de uma montagem em que o destaque
    // usou índices compostos. Limpar a marca evita que uma linha comum herde
    // silenciosamente os índices daquela montagem anterior.
    rows[dest].usesItems = 0;
    rows[dest].schedule = 0;
    rows[dest].listContinues = rows[dest].total = 0;
    snprintf(rows[dest].title_text, sizeof rows[dest].title_text, "%s", cf->title_text);
    // "Continuar assistindo" e a unica landscape: e o
    // `continueWatchingCardStyle: "card"` do perfil. Todo o resto e poster 2:3.
    // `continueWatchingCardStyle`: "card" e "largo" desenham landscape, "poster"
    // usa o mesmo 2:3 das outras fileiras. E a preferencia, nao o tipo da
    // fileira, que decide a forma.
    rows[dest].kind = (!strcmp(cf->key2, "continue_watching")
                              && settings_cw_style() != 2)
                           ? ROW_CONTINUE : profileCatalog(cf->title_text);
    if (!strcmp(cf->key2, "continue_watching")) {
      if (settings_cw_style() == 2) rows[dest].kind = ROW_NORMAL;
    } else if (!hasHighlight && cf->n > 0 && cf->base[0] && cf->catId[0]) {
      rows[dest].kind = ROW_HIGHLIGHT;
      hasHighlight = 1;
      highlightIndex = dest;
    }
    // MAX_CARDS - 1: a ultima coluna e do card "Ver tudo". Sem reservar, uma
    // fileira cheia empurraria o card para fora do vetor de animacao.
    rows[dest].n   = cf->n > 12 ? 12 : cf->n;
    // UMA COLUNA A MAIS: o card "Ver tudo" no fim. So em fileira que veio de um
    // CATALOGO de addon — "Continuar assistindo" e as listas do Trakt nao tem
    // continuacao para pedir (o base fica vazio nelas).
    // Um catalogo pode responder vazio validamente. Mantemos o titulo da
    // fileira como estado visivel, mas nao inventamos um card "Ver tudo" sem
    // nenhum item para representar a consulta.
    rows[dest].seeAll = (cf->n > 0 && cf->base[0] && cf->catId[0]) ? 1 : 0;
    snprintf(rows[dest].base,  sizeof rows[dest].base,  "%s", cf->base);
    snprintf(rows[dest].catId, sizeof rows[dest].catId, "%s", cf->catId);
    snprintf(rows[dest].catKind, sizeof rows[dest].catKind, "%s", cf->kind);
    rows[dest].ini = cf->ini;
    if (!strcmp(cf->key2, "continue_watching")) {
      Row *cw = &rows[dest];
      int c, nm = 0;
      for (c = 0; c < cf->n && c < CAT_MAX; c++) {
        int idx = cf->ini + c;
        const CatItem *it = cat_item(idx);
        if (settings_cw_order() == CWO_SPLIT && it && cwo_e_future(it->imdb))
          nextHome[nNextHome++] = idx;
        else cwHome[nm++] = idx;
      }
      cw->listContinues=1;cw->total=nm;cw->n=nm<CW_PAGE?nm:CW_PAGE;
      cw->seeAll=0;
    }
    snprintf(rows[dest].key2, sizeof rows[dest].key2,
             "%s", cf->key2);
    dest++;
  }
  // UMA TERCEIRA OPÇÃO NO DESTAQUE. A fonte principal continua sendo a
  // primeira fileira escolhida pela conta; quando ela tem só dois títulos, a
  // terceira posição vem do próximo catálogo que já foi carregado. Assim o
  // card é real e comparável aos outros (arte, logo e metadados próprios), sem
  // fabricar um placeholder nem alterar a ordem das fileiras originais.
  if (highlightIndex >= 0 && highlightIndex < dest &&
      rows[highlightIndex].n < HIGHLIGHT_OPTIONS) {
    Row *d = &rows[highlightIndex];
    int baseN = d->n;
    int c, r;
    for (c = 0; c < baseN && c < MAX_CARDS; c++) d->items[c] = d->ini + c;
    d->usesItems = 1;
    for (r = highlightIndex + 1;
         r < dest && d->n < HIGHLIGHT_OPTIONS; r++) {
      Row *source2 = &rows[r];
      if (!source2->base[0] || !source2->catId[0]) continue;
      for (c = 0; c < source2->n && d->n < HIGHLIGHT_OPTIONS; c++) {
        int idx = source2->ini + c;
        int repeated2 = 0, k;
        if (idx < 0 || idx >= cat_n()) continue;
        for (k = 0; k < d->n; k++)
          if (d->items[k] == idx) { repeated2 = 1; break; }
        if (repeated2) continue;
        d->items[d->n++] = idx;
      }
    }
  }
  if (col_n()) {
    // GRUPOS DE COLECAO entram no fim, na ordem em que a conta os declarou.
    // A ordem da home e a ordem que a pessoa escolheu na conta (catordem) ou
    // na TV (row_merge); esta lista so ACRESCENTA o que a conta tem e a home
    // ainda nao mostra. Nenhuma tabela fixa reordena por cima.
    for(int i=0;i<col_n() && dest<MAX_ROW;i++) {
      const ColFolder *folder=col_folder(i);
      int groupWatched=0;
      if(!folder||!folder->group[0])continue;
      for(int j=0;j<dest;j++) {
        char key2[192];col_key_group(folder->group,key2,sizeof key2);
        if(!strcmp(rows[j].key2,key2)){groupWatched=1;break;}
      }
      if(groupWatched)continue;
      { Row v={0};
        v.n=col_group(folder->group,v.folders,MAX_CARDS);
        if(!v.n)continue;
        v.kind=ROW_CATALOGS;
        col_key_group(folder->group,v.key2,sizeof v.key2);
        snprintf(v.title_text,sizeof v.title_text,"%s",folder->group);
        rows[dest++]=v;
      }
    }
  }
  // SCHEDULE ROW: opt-in (it registers switched off, see row_optional). Built
  // only when it has something to show; empty, it is still registered so the
  // rows sheet keeps offering it.
  if (dest < MAX_ROW) {
    static Row ag;
    // ON but EMPTY still goes on the Home, title plus a one-line reason, and
    // focus skips it (no columns). Hiding it made "I switched it on and
    // nothing happened" (Roro, 1.5.76).
    if (scheduleBuildRow(&ag) > 0 ||
        (!row_hidden(ROW_SCHEDULE_KEY) && row_on_local(ROW_SCHEDULE_KEY)))
      rows[dest++] = ag;
    else row_register(ROW_SCHEDULE_KEY, "Schedule", "", "series", 0);
  }
  // FORMA E TAMANHO ESCOLHIDOS POR FILEIRA (preferencias locais legadas).
  // Aplicado AQUI, antes da normalizacao do Top 10 logo abaixo: quem escolhe
  // "Top 10" espera a pilha com o ranking, e ela sai daquele laco. Depois dele,
  // a mesma escolha viraria uma fileira de cartazes de 212 px — o ajuste
  // pareceria sem efeito.
  for(int i=0;i<dest;i++) {
    int t = row_kind(rows[i].key2);
    rows[i].scale = row_scale(rows[i].key2);
    if (t != ROW_KIND_AUTO) rows[i].kind = kindDaChoice(t);
  }
  for(int i=0;i<dest;i++) {
    Row *s=&rows[i];s->stackN=0;
    if(s->kind==ROW_TOP10 && s->base[0] && s->catId[0]) {
      s->stackN=s->n;s->n=1;s->seeAll=0;
    }
  }
  // Um retorno do player e contexto, nao catalogo: entra acima das fileiras e
  // desaparece quando nao existe sessao incompleta. Nao duplica dados nem faz
  // rede; aponta para o item que o player acabou de atualizar em memoria.
  if (resumeId[0]) resumeIndex = cat_index_by_imdb(resumeId);
  if (resumeIndex >= 0 && dest < MAX_ROW) {
    memmove(rows + 1, rows, sizeof(Row) * (size_t)dest);
    memset(&rows[0], 0, sizeof rows[0]);
    snprintf(rows[0].title_text, sizeof rows[0].title_text, "Resume now");
    snprintf(rows[0].key2, sizeof rows[0].key2, "last_session");
    rows[0].kind = ROW_RET;
    rows[0].ini = resumeIndex; rows[0].n = 1;
    dest++;
  }
  // --- ESCOLHA LOCAL: registro, ordem, ocultacao e LIMITE --------------------
  //
  // POR QUE AQUI E NAO NA DESCOBERTA. A descoberta ja corta o que vai PEDIR
  // pela rede (menos fileiras = menos GET, e e la que o limite economiza
  // trabalho de verdade), mas ela nao conhece a lista final: o feed dos amigos,
  // os grupos de colecao e "Retomar agora" nascem aqui. O limite que a pessoa
  // ve tem de valer sobre o que a tela desenha, entao o corte final e neste
  // ponto — e e um corte na LISTA, nao no desenho: fileira invisivel desenhada
  // continuaria custando quadro.
  //
  // Cortar a lista e seguro para o foco e para a rolagem porque as duas coisas
  // sao reencontradas por CHAVE mais abaixo, nunca por indice.
  {
    // static, e nao pilha: sao ~35 KB e esta funcao ja carrega dois vetores
    // desse tamanho (antigas, orig). Roda so no fio de desenho.
    static Row arrangement[MAX_ROW];
    const char *ch[MAX_ROW], *ti[MAX_ROW];
    int ord[MAX_ROW], q, k, w = 0, lim = row_limit();
    for (q = 0; q < dest; q++) {
      // REGISTRA TAMBEM O QUE VAI SAIR abaixo. E o registro que deixa a tela de
      // Ajustes RELIGAR uma fileira desligada: desligada, ela nao existe mais
      // nem aqui nem em cat_row(), e sem a lista de conhecidas desligar
      // seria irreversivel pela TV.
      // Addon vazio: quem sabe o nome dele e a descoberta, que registra a mesma
      // chave com ele (o primeiro a saber preenche). Daqui saem o TIPO do
      // catalogo e a CONTAGEM, que so existem depois de a fileira ser montada.
      if (strcmp(rows[q].key2, "last_session")) {
        // GRUPO DE COLECOES leva o nome do addon dominante, para a tela de
        // fileiras agrupa-lo junto dos catalogos daquele addon ("deixar
        // agrupado as fileiras e colecoes por addons"). Misto ou sem addon
        // fica "" e a tela o rotula "Colecao".
        const char *addonName = "";
        if (!strncmp(rows[q].key2, "collection_", 11)) {
          char id[96];
          if (col_group_addon(rows[q].title_text, id, sizeof id))
            addonName = addons_name_by_id(id);
        }
        row_register(rows[q].key2, rows[q].title_text,
                      addonName, rows[q].catKind, rows[q].n);
      }
      ch[q] = rows[q].key2;
      ti[q] = rows[q].title_text;
    }
    row_write_log();
    // A lista de Ajustes passa a espelhar ESTA ordem enquanto ninguem tiver
    // reordenado. Sem isto o primeiro movimento em Ajustes reembaralhava a home
    // inteira em vez de mover uma fileira — ver row_mirror_order. O titulo
    // vai junto para a chave resgatada de tabela cheia nao mostrar a si mesma.
    row_mirror_order(ch, ti, dest);
    // "Retomar agora" e contexto do player, nao fileira de catalogo: fica presa
    // no topo, fora da ordem e fora do liga/desliga. Ela aparece por causa de
    // uma sessao interrompida e desaparece sozinha; deixar a pessoa mover ou
    // desligar uma fileira que ela nao controla seria um ajuste fantasma.
    if (dest > 0 && !strcmp(rows[0].key2, "last_session"))
      arrangement[w++] = rows[0];
    q = row_merge(ch, dest, ord, MAX_ROW);
    for (k = 0; k < q && w < MAX_ROW; k++) {
      Row *f = &rows[ord[k]];
      int j, repeated = 0;
      if (!strcmp(f->key2, "last_session")) continue;
      if (row_hidden(f->key2)) continue;
      // UMA FILEIRA POR CHAVE (issue #127, "Proximos episodios" duplicada na
      // C9 do dono). A chave e a identidade da fileira em todo o resto — foco,
      // rolagem, registro, ordem —, e duas com a mesma chave desenhariam o
      // mesmo conteudo duas vezes. Nenhum caminho medido produz isso, mas a
      // home tem de ser idempotente sobre o que chega; e o log diz de onde
      // veio se voltar a acontecer.
      for (j = 0; j < w && !repeated; j++) repeated = !strcmp(arrangement[j].key2, f->key2);
      if (repeated) {
        printf("[home] repeated row discarded: %s\n", f->key2);
        continue;
      }
      arrangement[w++] = *f;
    }
    // QUANTAS FILEIRAS ESTE CORTE ENGOLIU. O aviso do fim da home contava so
    // `desc_catalogs_outside()` — catalogos que a DESCOBERTA nao chegou a pedir.
    // O corte daqui e outro: ele acontece depois, sobre a lista ja montada, e
    // pega tambem as fileiras de COLECAO, que nao passam pela descoberta.
    //
    // E o relato do rawldon (#30): ligar o Trakt fez colecoes sumirem da home.
    // Nao sumiram — foram empurradas para fora do limite pelas fileiras que o
    // Trakt trouxe, e como elas nao sao catalogo, o aviso que existe desde o
    // #11 nao dizia nada. Silencio, que e exatamente o defeito que aquele aviso
    // foi criado para nao deixar acontecer.
    //
    // Fileira que a pessoa DESLIGOU nao conta: ela ja saiu no laco acima, e
    // anunciar como "cabe mais uma" o que ela mandou embora seria ruido.
    // O LIMITE CONTA O QUE CUSTA REQUISICAO, E SO ISSO.
    //
    // A definicao esta escrita em discovery.c, onde o mesmo numero e aplicado:
    // "corta o que vai ser PEDIDO pela rede, e nao o desenho: sete fileiras tem
    // de custar sete GET, senao o ajuste economiza pixel e nao trabalho".
    //
    // Aqui ele estava sendo aplicado uma SEGUNDA vez, sobre a lista ja montada,
    // e nessa lista entram coisas que nao pedem nada a rede: as fileiras de
    // COLECAO (pastas que ja estao em memoria) e as fixas — "Continuar
    // assistindo", "Amigos assistindo", "Retomar agora". Elas consumiam vagas
    // de um orcamento que existe para poupar REDE, e o que sobrava do teto era
    // cortado pelo fim — que e onde as colecoes entram (ver o bloco de col_n()
    // acima). Com o Trakt ligado, as fileiras dele empurravam o corte para
    // cima e as colecoes eram as primeiras a cair. E a metade do #30 que o
    // conserto da assinatura nao resolvia.
    //
    // Agora so conta quem tem `base` e `catId`, que e exatamente o par que
    // define um catalogo de addon — a mesma condicao que decide o card
    // "Ver tudo" mais acima. MAX_ROW continua sendo o teto duro da estrutura.
    // COMPACTA, NAO TRUNCA. Truncar no primeiro catalogo excedente jogaria fora
    // tudo que vem DEPOIS dele — e as fileiras de colecao entram justamente no
    // fim da lista. O corte tem de pular o catalogo que passou do orcamento e
    // seguir, deixando passar quem nao pede rede.
    { int q2, net = 0, kept = 0;
      for (q2 = 0; q2 < w; q2++) {
        int asksNet = arrangement[q2].base[0] && arrangement[q2].catId[0];
        if (asksNet && ++net > lim) continue;
        if (kept != q2) arrangement[kept] = arrangement[q2];
        kept++;
      }
      cutByLimit = w - kept;
      w = kept; }
    memcpy(rows, arrangement, sizeof(Row) * (size_t)w);
    dest = w;
  }
  // "PROXIMOS EPISODIOS" LOGO ABAIXO DA RETOMADA (issue #127) — e onde o web
  // poe a `upcoming_section`. Mesma forma, tamanho e tipo da retomada (a copia
  // leva o que row_kind/row_scale decidiram para ela). Retomada escondida pela
  // pessoa leva esta junto; retomada que ficou SO com futuros da o lugar a esta,
  // em vez de sobrar um cabecalho sem card.
  if (nNextHome) {
    int c = -1, q, already = 0;
    for (q = 0; q < dest; q++) {
      if (c < 0 && !strcmp(rows[q].key2, "continue_watching")) c = q;
      if (!strcmp(rows[q].key2, "upcoming_section")) already = 1;
    }
    if (c >= 0 && !already) {
      Row u = rows[c];
      u.listContinues=2;u.total=nNextHome;
      u.n=nNextHome<CW_PAGE?nNextHome:CW_PAGE;
      u.seeAll = 0;
      snprintf(u.title_text, sizeof u.title_text, "%s", "Pr\xc3\xb3ximos epis\xc3\xb3""dios");
      snprintf(u.key2, sizeof u.key2, "upcoming_section");
      if (rows[c].n < 1) rows[c] = u;
      else if (dest < MAX_ROW) {
        memmove(rows + c + 2, rows + c + 1, sizeof(Row) * (size_t)(dest - c - 1));
        rows[c + 1] = u;
        dest++;
      }
    }
  }
  nRows = dest;
  resumeApplied = resumeRev;
  lastRevision = revision;
  rowsApplied = nCat;
  prefsApplied = sign;
  memset(animFocus, 0, sizeof animFocus);
  memset(revArt, 0, sizeof revArt);
  memset(cardColumn, -1, sizeof cardColumn);
  memset(velX, 0, sizeof velX);
  memset(scrollX, 0, sizeof scrollX);
  for (r = 0; r < nRows; r++)
    for (int a = 0; a < nOld; a++)
      if (!strcmp(rows[r].key2, old[a].key2)) {
        if(rows[r].listContinues && old[a].listContinues)
          rows[r].n=old[a].n<rows[r].total?old[a].n:rows[r].total;
        if(rows[r].kind==ROW_TOP10 && old[a].kind==ROW_TOP10 &&
           !old[a].stackN && old[a].seeAll && rows[r].stackN) {
          rows[r].n=rows[r].stackN<10?rows[r].stackN:10;
          rows[r].stackN=0;rows[r].seeAll=1;
        }
        break;
      }
  expRow = expColumn = -1; expOpens = 0.0f;
  expClosesRow = expClosesCol = -1; expCloses = 0.0f;
  homeUpdateRefsArt();
  if (nRows < 1) return;
  {
    int cols[MAX_ROW], k;
    // PRESERVAR O FOCO. focus_start faz memset e zera fileira e coluna, e a
    // descoberta agora publica o catalogo A CADA FILEIRA que chega da rede —
    // sao ~16 publicacoes nos primeiros segundos. Com o reset, o foco do dono
    // saltaria para o primeiro card umas dezesseis vezes enquanto ele tenta
    // navegar. Antes isso nao aparecia porque a publicacao era unica.
    //
    // A fileira e reencontrada pela CHAVE do catalogo, nao pelo indice: uma
    // fileira nova pode entrar no meio (a ordem vem de art/fileiras.txt), e o
    // indice antigo passaria a apontar para outra coisa.
    for (k = 0; k < nRows; k++)
      cols[k] = rows[k].n + (rows[k].seeAll ? 1 : 0);
    focus_start(&focus, nRows, cols);
    posApplyTable(posLive, nPosLive, posLiveFocus, posLiveCol);
  }
  // Diz TAMBEM o limite e quantas vinham do catalogo. Com um numero so, uma
  // home de 5 fileiras nao distinguia "o limite e 5" de "so 5 catalogos
  // responderam" — as duas perguntas que o dono faz quando a home vem curta.
  printf("[home] %d rows on screen (limit %d, %d row(s) in the catalog)\n",
         nRows, row_limit(), nCat);
}

int home_has_rows(void) { return nRows > 0; }

void home_update(float dt, Uint32 now) {
  syncRows();
  { float target = (!focusHero && settings_focus_darkens()) ? 1.0f : 0.0f;
    if (settings_animations_reduced()) darkenFocus = target;
    else { float k = dt * 8.0f; if (k > 1.0f) k = 1.0f;
           darkenFocus += (target - darkenFocus) * k; } }
  { int p = heroPosOf(heroIntent());
    for (int i = 0; i < 16; i++) {
      float target = i == p ? 1.0f : 0.0f;
      if (settings_animations_reduced()) { pointA[i] = target; pointV[i] = 0; }
      else pointA[i] = anim_spring2(&pointV[i], pointA[i], target, dt, NV_SPRING2_SCROLL);
    } }
  if(!focusHero)homeFreeUntil(focus.row,focus.column+1);
  updateFormatCollections();
  // Primeira batida da home viva: ancora o ocio do carrossel no "agora", nao
  // no zero do BSS (ver nota em heroUltKey).
  if (!heroUltKey) heroUltKey = now;

  // A Home continua atualizando catalogo e progresso enquanto uma tela de
  // detalhe/player esta na frente, mas o hero nao pode mudar escondido. Se a
  // troca vencer nesse intervalo, a volta exibiria uma arte que nunca foi
  // observada e a seleção de logo poderia divergir do detalhe que acabou de
  // sair. O relógio é rearmado na volta, preservando a escolha visível.
  const int heroHidden = detail_is_open() || player_is_open();
  static int heroHiddenBefore;
  if (heroHidden) {
    if (!heroHiddenBefore) {
      // Um desejo armado antes da abertura nao pode ser efetivado pelo
      // desenho que ainda aparece por baixo durante a transição.
      heroWanted = -1;
      heroPendingEm = now;
    }
    heroUltKey = now;
    heroHiddenBefore = 1;
  } else if (heroHiddenBefore) {
    heroUltKey = now;
    heroPendingEm = now;
    heroSwapEm = now + NV_HERO_INTERVAL_MS;
    heroWanted = -1;
    heroHiddenBefore = 0;
  }

  const int motionReduced = settings_animations_reduced();
  if (okPressing && focus_can_pressure_long())
    // O MESMO NV_HOLD_MS do indicador circular E o gatilho; ambos precisam
    // avancar no mesmo tempo. O antigo feedback de 110 ms abria cedo demais.
    okHold = anim_clamp((now - okSince) / (float)NV_HOLD_MS, 0.0f, 1.0f);
  else if (!okPressing)
    okHold = 0.0f;
  if (okPressing && okHold >= 1.0f && !okLongFired) {
    okLongFired = 1;
    okConsumeRelease = 1;
    okPressing = 0;
    okSince = 0;
    // O menu contextual continua sendo o dono das acoes e da UI. A home so
    // dispara uma vez no limiar e consome o KEYUP seguinte.
    if (!focusHero && rows[focus.row].kind == ROW_RET) ctx_mark_resumed();
    ctx_open(focusHero ? heroCurrent : rowItemIndex(&rows[focus.row], focus.column));
  }

  // O catalogo pode encolher entre duas respostas. Normalizar os indices do
  // carrossel evita que um estado stale caia no wrap de cat_item().
  { int total = nCollectionHero();
    if (heroCurrent < 0 || heroCurrent >= total) heroCurrent = 0;
    // COMECAR DENTRO DO CONJUNTO — E SO QUANDO O DESTAQUE ESTA NO COMANDO.
    //
    // `focusHero` e a condicao que faltava, e a falta dela foi um defeito de
    // tela inteira: nas fileiras o heroi segue o CARD em foco, e o card quase
    // nunca esta entre os dez do conjunto. Sem esta guarda, o quadro seguinte a
    // cada movimento via `heroCurrent` "fora da lista" e o devolvia para o
    // primeiro item — a arte voltava para o mesmo titulo a cada passo, que e o
    // "travado no Tenet e piscando mesmo movendo" que o dono relatou.
    //
    // Com o destaque em foco a regra continua valendo e continua necessaria:
    // ali o contador "3 / 10" tem de corresponder a arte, e um `heroCurrent`
    // fora do conjunto nao tem posicao para mostrar.
    if (!heroHidden && focusHero && heroNList() > 0 && heroPosOf(heroCurrent) < 0) {
      int first = heroIdxEm(0);
      if (first >= 0) heroCurrent = heroPrev = heroPending = first;
    }
    if (heroPrev < 0 || heroPrev >= total) heroPrev = heroCurrent;
    if (heroPending < 0 || heroPending >= total) heroPending = heroCurrent;
  }

  // O HERO SEGUE O FOCO. Pedido do dono, e e uma DIVERGENCIA DELIBERADA do app
  // web: medi duas vezes com o foco andando de verdade (o card mudou de "54
  // minutos restantes" para "1h 12m restantes") e a arte do
  // `.home-hero-backdrop` continuou a mesma — no web ela nao acompanha a
  // selecao. Fica registrado para ninguem "corrigir" isto de volta achando que
  // e desvio: e melhoria escolhida, nao erro.
  //
  // Enquanto ha foco num card, o carrossel automatico nao roda: duas fontes
  // mexendo na mesma arte dariam trocas em cima da escolha do usuario.
  if (!heroHidden) {
  {
    int target = -1;
    // COM O DESTAQUE EM FOCO, a arte e escolhida por ele — pela seta ou pelo
    // carrossel — e nao pelo card que ficou para tras nas fileiras.
    if (!focusHero && focus.row >= 0 && focus.row < nRows) {
      int i = rowItemIndex(&rows[focus.row], focus.column);
      if (rows[focus.row].kind == ROW_CATALOGS)
        i = -1;
      else if (focus.column >= rows[focus.row].n) i = -1;
      if (i >= 0 && i < cat_n()) target = i;
    }
    // TROCA SO COM O FOCO EM REPOUSO. `heroPending` e o candidato; enquanto o
    // dono anda pela fileira ele muda a cada passo e o relogio reinicia, entao
    // nenhuma troca chega a acontecer. Quando o foco para por
    // NV_HERO_REST_MS, o candidato vira o heroi.
    //
    // Isto nao e so estetica: cada troca pede uma textura de 1920 (~8 MB), e
    // atravessar uma fileira pedia uma dezena delas em dois segundos — o cache
    // estourava e despejava os posteres visiveis. Ver a nota em layout.h.
    if (target >= 0 && target != heroPending) {
      // A SINGLE PRESS SKIPS THE REST (Roro, 1.5.97: up to half a second
      // before the spotlight followed the card). The rest exists for the focus
      // that crosses a row; a step that comes long after the previous one is
      // someone stopping on this card, so its art starts decoding now.
      static Uint32 heroStepEm;
      int isolated = now - heroStepEm >= NV_HERO_STEP_ISOLATED_MS;
      heroStepEm = now;
      heroPending = target;
      heroPendingEm = isolated ? now - NV_HERO_REST_MS : now;
      // A switch announced but not on screen yet belongs to a card the focus
      // already left: drop it, so walking on keeps the art that is there
      // instead of flashing the card the walk started from.
      if (heroWanted >= 0 && heroWanted != heroCurrent) heroWanted = -1;
      // AQUECE O ARQUIVO JA, no passo do foco e nao no da troca. O pedido de
      // 1920 so acontecia quando o candidato virava heroi desejado — depois do
      // repouso — e o download+decode de uma arte de tela cheia nao cabe no
      // prazo de NV_HERO_WAIT_MS: o log do #39 media arte chegando entre
      // ~700 ms e ~8,6 s DEPOIS do estouro. tex_file baixa para o cache de
      // disco por um pedido de 128 px — centavos de textura, nao os ~8 MB do
      // hero — e quem atravessa a fileira rapido tem o decode descartado por
      // requestStale antes de virar textura. Quando a troca enfim acontece,
      // ensureLocal acha o arquivo no disco e so resta o decode.
      { const char *hot = art_by_identity(target, 2);
        if (hot) tex_file(hot); }
      // Voltou para a arte que ja esta no ar: cancela a troca que ainda nao
      // aconteceu, senao ela dispararia depois sem ninguem ter pedido.
      if (heroPending == heroCurrent) heroWanted = -1;
    }
    if (target >= 0 && heroPending != heroCurrent &&
        now - heroPendingEm >= NV_HERO_REST_MS) {
      // So ANUNCIA o desejo. Quem efetiva a troca e o desenho, quando a textura
      // da arte nova estiver pronta — ver heroWanted.
      if (heroWanted != heroPending) heroWantedEm = now;
      heroWanted = heroPending;
    } else if (target < 0 && now >= heroSwapEm && settings_hero_rotation() &&
               (!focusHero || now - heroUltKey >= HOME_HERO_IDLE_MS) &&
               // Com o trailer tocando, preparando ou ainda dentro da janela
               // finita de fonte, o carrossel espera. Se o ajuste for desligado
               // ou o prazo vencer, heroTrailerHolding libera a rotacao no
               // mesmo quadro e home_trailer_step fecha o elemento velho.
               !heroTrailerHolding(now)) {
      // Sem card em foco, agenda o proximo item e deixa o desenho efetivar a
      // troca somente quando a textura ou o placeholder ja estiver pronto.
      // A MESMA LISTA QUE A SETA PERCORRE. O carrossel andava pelo catalogo
      // inteiro; com o contador na tela isso viraria um "3 / 281" que ninguem
      // atravessa e que contradiz o que a seta faz.
      int total = heroNList();
      int pos = heroPosOf(heroCurrent);
      int next = total > 0 ? heroIdxEm(((pos < 0 ? 0 : pos) + 1) % total) : 0;
      if (next < 0) next = 0;
      heroPending = next;
      heroPendingEm = now - NV_HERO_REST_MS;
      // O carrossel tambem ganha o arquivo quente: o proximo item ja e
      // conhecido aqui, muito antes de o prazo de espera comecar a contar.
      { const char *hot = art_by_identity(next, 2);
        if (hot) tex_file(hot); }
      if (heroWanted != next) heroWantedEm = now;
      heroWanted = next;
      heroSwapEm = now + NV_HERO_INTERVAL_MS;
    }
  }
  }
  // Relogio da expansao. Zera a cada movimento; conta so com o foco parado.
  if (settings_expand_poster()) {
    if (focus.row != expRow || focus.column != expColumn) {
      // The open card closes on the spring below, not in one frame.
      if (expOpens > 0.01f && !motionReduced) {
        expClosesRow = expRow; expClosesCol = expColumn; expCloses = expOpens;
      }
      expRow = focus.row; expColumn = focus.column;
      expSince = now;
      expOpens = 0.0f;
    }
    { float lag = settings_expand_poster_delay();
      int ready = expSince && (now - expSince) >= (Uint32)(lag * 1000.0f);
      expWaited = ready;
      // Fileira DEITADA (e a de continuar assistindo) ja mostra a arte larga:
      // nao ha para o que expandir.
      if (ready && canExpand(focus.row))
        expOpens = motionReduced ? 1.0f
                   : anim_spring(expOpens, 1.0f, dt, NV_SPRING_SCREEN); }
  } else {
    expOpens = 0.0f; expRow = expColumn = -1; expWaited = 0;
  }
  if (expClosesRow >= 0) {
    expCloses = motionReduced ? 0.0f : anim_spring(expCloses, 0.0f, dt, NV_SPRING_SCREEN);
    if (expCloses < 0.002f) { expCloses = 0.0f; expClosesRow = expClosesCol = -1; }
  }

  if (heroLeaves > 0.0f) {
    heroLeaves -= dt * (1000.0f / NV_HERO_FADE_MS);
    if (heroLeaves < 0.0f) heroLeaves = 0.0f;
    heroEnters = motionReduced ? 1.0f : 1.0f - heroLeaves;
  } else {
    heroEnters = 1.0f;
  }

  // O passeio automatico do foco era so para ver o protótipo se mexendo sem
  // ninguem no controle. Com o app navegavel ele atrapalha: rouba o foco no
  // meio de qualquer teste.

  for (int r = 0; r < nRows; r++) {
    int nAnim = rows[r].n + (rows[r].seeAll ? 1 : 0);
    int first;
    cardWindow(r,nAnim,&first,&nAnim);
    for (int c = first; c < nAnim; c++) {
      // UM FOCO POR VEZ. Com o destaque em foco, o card que ficou para tras
      // continuava com o anel aceso: a tela mostrava dois lugares selecionados
      // e o D-pad so obedecia a um deles. O `foco` nao e zerado — ele guarda
      // onde a pessoa estava, e e para la que o baixo devolve.
      float target = (!focusHero && focus_index(&focus, r, c)) ? 1.0f : 0.0f;
      (*cardFocus(r,c)) = motionReduced
                     ? target
                     : anim_spring((*cardFocus(r,c)), target, dt,
                                 target > (*cardFocus(r,c)) ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }
    if (r == focus.row) {
      // Roda so o necessario para o item focado caber na area util. Deslocar
      // proporcional a coluna, como estava, jogava o primeiro card para fora da
      // tela assim que o foco ia para o segundo — some conteudo a esquerda sem
      // que o usuario tenha andado ate la.
      // A folga cobre TUDO o que o card em foco tem por fora da caixa em
      // repouso — escala, abertura 16:9 e anel. Ver leftoverRightFocus (#103).
      // `expOpens` so vale para a coluna que esta aberta: o alvo acompanha a
      // abertura enquanto ela acontece, e a fileira desliza junto em vez de
      // deixar o card crescer para fora da tela.
      float opens = (r == expRow && focus.column == expColumn) ? expOpens : 0.0f;
      float target = targetScrollRow(r, focus.column, scrollX[r], opens);
      scrollX[r] = anim_spring2_reduced(&velX[r], scrollX[r], target, dt,
                                       NV_SPRING2_SCROLL, motionReduced);
    }
  }

  // A FILEIRA EM FOCO FICA SEMPRE NO MESMO Y, e as de cima SOMEM.
  //
  // Observado nas duas capturas de referencia do dono: com o foco em "Continuar
  // assistindo" esse titulo aparece na mesma altura em que, ao descer uma
  // fileira, aparece "For You - Filme". A fileira anterior nao sobe — ela deixa
  // de ser desenhada. Palavras dele: "quando desce uma linha as coisas somem e
  // nao sobem".
  //
  // O que estava aqui era uma CAMERA: mantinha a fileira em foco dentro de um
  // viewport e rolava o minimo necessario. Isso desliza tudo para cima, e foi o
  // que fez o texto do hero passar por cima do titulo da fileira.
  //
  // O deslocamento e a soma das fileiras ANTES da que tem foco, entao o topo da
  // focada cai exatamente em NV_SHELF_TOP. Continua com mola: o salto seco
  // entre fileiras de alturas diferentes le como corte, nao como navegacao.
  float targetY = 0.0f;
  if (focusHero) {
    // ROLAGEM NEGATIVA: as fileiras sao desenhadas em NV_SHELF_TOP - scrollY,
    // entao empurra-las para baixo e o mesmo movimento de sempre com o sinal
    // trocado — a mola que ja existe faz a ida e a volta, e nao ha um segundo
    // relogio para descasar do primeiro.
    targetY = -NV_HOME_HERO_PUSHES;
  } else {
    int r = focus.row;
    for (int i = 0; i < r && i < nRows; i++)
      targetY += headRow(i) + heightTotalRow(i) + rowGap();
  }
  scrollY = anim_spring2_reduced(&velY, scrollY, targetY, dt,
                                NV_SPRING2_SCROLL, motionReduced);

  // Mantem um snapshot vivo para a proxima publicacao incremental. O
  // sincronizador ainda usa posCapture como fallback nos testes/caminhos que
  // nao passam por este loop, mas no arranque normal este snapshot e tomado
  // antes de um worker trocar o bloco de catalogo.
  posCapture();

}

// ---------- Hero do layout moderno legacy ----------------------------------
//
// A mídia ocupa a direita dos 650px superiores; o texto fica no bloco esquerdo
// e as fileiras rolam em um viewport independente abaixo. O hero não captura
// foco: a navegação espacial começa no primeiro card, como no DOM legacy.
// Rect da ARTE do hero no ultimo quadro. A tela de detalhe le isto para
// comecar o backdrop dela EXATAMENTE onde a arte ja estava, em vez de aparecer
// do nada: o fundo e o mesmo do titulo, entao ele nao deve piscar nem crescer.
static GfxRect heroArtRect = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
void home_hero_rect(float *x, float *y, float *w, float *h) {
  *x = heroArtRect.x; *y = heroArtRect.y;
  *w = heroArtRect.w; *h = heroArtRect.h;
}

// `saida` = 0..1 de quanto o detalhe ja tomou a tela. So o TEXTO do hero sai
// (desce e apaga); a arte fica parada, porque e a mesma arte que o detalhe vai
// usar. Era isso que faltava para a abertura ler como rearranjo de layout e
// nao como troca de tela.
static void drawHero(Uint32 now, float out2) {
  (void)now;
  const int motionReduced = settings_animations_reduced();
  float aArt = 1.0f;
  // MEDIDO no app web: .home-modern-hero-media fica em x=555, y=0, 1421x670.
  // A conta que estava aqui (0.28*W - 56 = 481,6 de largura 1438) vinha de
  // proporcao estimada e punha a arte 73px a esquerda do lugar.
  // Faixa ou tela cheia, conforme `modernHeroFullScreenBackdropEnabled`. Sao os
  // dois estados da MESMA tela, nao dois layouts — e cada um tem a sua rampa de
  // degrade, medida separadamente (ver GFX_HERO e GFX_HERO_FULL em gfx.c).
  int full = settings_hero_full();
  // Em tela cheia o bloco sobe 70px (ver layout.h).
  GfxMode modeHero = full ? GFX_HERO_FULL : GFX_HERO;
  GfxRect r = full ? (GfxRect){ 0, 0, NV_SCREEN_W, NV_HERO_FULL_H }
                    : (GfxRect){ NV_HERO_ART_X, 0, NV_HERO_ART_W, NV_HERO_ART2_H };

  if(focus.row>=0 && focus.row<nRows && rows[focus.row].kind==ROW_SOCIAL) {
    float x=settings_content_x(),a=1-out2;
    gfx_rect((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,GFX_SOCIAL,0,0,0,0,1,1,1,1);
    const Row *s=&rows[focus.row];
    const CatItem *p=(rowItemIndex(s, focus.column) >= 0)
                    ?cat_item_exact(rowItemIndex(s, focus.column)):NULL;
    if(p) {
      const char *art_img=art_hero_of_item(p);   // tela cheia: arte grande
      GLuint ta=art_img?tex_get_hero(art_img):0;
      if(art_img)live_color_set(art_img,LIVE_COLOR_HOME);
      // A atividade continua com um ambiente discreto, mas quando o Trakt
      // trouxe arte real ela vira o assunto do hero. A pessoa fica apenas na
      // ficha social, onde o avatar tem contexto e não compete com o titulo.
      if(ta){gfx_tex_aspect_current=tex_aspect(art_img);
        gfx_rect(r,ta,modeHero,0,0,0,0,0,0,0,aArt);gfx_tex_aspect_current=0;}
      else if (!art_img) drawArtMissing(r, 0.0f, p, aArt);

      const char *name_str=p->socialName[0]&&strcmp(p->socialName,"Amigo")&&strcmp(p->socialName,"Friend")?p->socialName:NULL;
      char authorship[240];
      // A ACAO VEM EM PORTUGUES DO trakt.c ("assistiu", "assistindo agora") e
      // e montada aqui numa frase so: sem i18n() na peca, o txt_line traduzia
      // a frase inteira — que nao e chave — e o "Pedro · assistiu" saia em
      // portugues numa home em ingles (C9, 22/09). Mesmo defeito que social.c
      // ja tinha corrigido no cartao.
      const char *actionTr=p->socialAction[0]?i18n(p->socialAction):"";
      if(name_str&&actionTr[0])snprintf(authorship,sizeof authorship,"%s  ·  %s",name_str,actionTr);
      else if(name_str)snprintf(authorship,sizeof authorship,"%s",name_str);
      else snprintf(authorship,sizeof authorship,"%s",actionTr);
      txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,authorship,210,210,221,255,680),x,146,a);

      const char *urlPl=p->logo[0]?hero_art_url_logo_larg(p->logo,520):NULL;
      GLuint tl=urlPl?tex_get_larg(urlPl,520):0;
      if(tl&&tex_aspect(urlPl)>0){
        float ap=tex_aspect(urlPl),w=520,h=w/ap;
        if(h>104){h=104;w=h*ap;}
        gfx_rect((GfxRect){x,208,w,h},tl,tex_brand_dark(urlPl)?GFX_BRAND:GFX_TEXT,
                 0,0,0,0,1,1,1,a);
      } else if(p->title_text[0]) {
        txt_draw_alpha(txt_line_cut(TXT_COND_TITLE1,p->title_text,244,243,247,255,680),x,208,a);
      }
      if(p->direction[0])
        txt_draw_alpha(txt_line_cut(TXT_COND_CALLOUT,p->direction,230,231,238,255,680),x,326,a);
      if(p->meta[0])
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,p->meta,190,194,205,255,680),x,364,a);
      if(p->synopsis[0])
        txt_block(TXT_COND_HERO_SIN,p->synopsis,229,231,237,x,402,700,31,a,2);
    } else {
      const char *brand=extras_path_brand_name("trakt_wordmark");
      GLuint logo=tex_get(brand);
      float brandAsp=logo?tex_aspect(brand):2.66f;
      if(brandAsp<=0)brandAsp=2.66f;
      if(logo)gfx_rect((GfxRect){x,144,44*brandAsp,44},logo,GFX_BRAND,0,0,0,0,.96f,.94f,.95f,a);
      txt_draw_alpha(txt_line(TXT_COND_HERO_META,"YOUR COMMUNITY",210,191,199,255),x+44*brandAsp+24,154,a);
      txt_draw_alpha(txt_line(TXT_COND_TITLE1,"Good stories connect people.",244,243,247,255),x,226,a);
      txt_block(TXT_COND_HERO_SIN,"See what your friends are watching.\nYour next pick could start here.",187,190,202,x,330,740,36,a,2);
    }
    heroArtRect=r;
    return;
  }

  if(focus.row>=0&&focus.row<nRows&&rows[focus.row].kind==ROW_CATALOGS) {
    const ColFolder *folder=col_folder(rows[focus.row].folders[focus.column]);
    if(folder) {
      if(folder->editorial) {
        /* Art is authored for this rectangle, not cropped as a movie backdrop.
           The neutral canvas continues below it; no art behind the shelves. */
        float x=settings_content_x(),a=1-out2;
        GLuint art=tex_get_hero(folder->hero);
        GfxRect header={0,0,1920,500};
        if(folder->editorial==2&&tex_aspect(folder->hero)>0) {
          float aspect=tex_aspect(folder->hero);
          header.w=fminf(1920,header.h*aspect);header.h=header.w/aspect;
          header.x=1920-header.w;
        }
        if(art)gfx_rect(header,art,folder->editorial==2?GFX_EDITORIAL:GFX_TEXT,0,0,0,0,1,1,1,a);
        heroArtRect=header;
        int director=!strcasecmp(folder->group,"Directors");
        const char *section=director?"DIRECTORS":!strcmp(folder->group,"Streaming")?"STREAMING":!strcmp(folder->group,"Themes")?"THEMES":!strcmp(folder->group,"Genres")?"GÊNEROS":"COLLECTIONS";
        txt_draw_alpha(txt_line(TXT_COND_HERO_META,section,190,193,200,255),x,122,a);
        txt_block(TXT_COND_TITLE1,folder->title,244,243,247,x,183,860,72,a,2);
        char caption[160];
        snprintf(caption,sizeof caption,"%s  ·  %d %s",i18n(director?"Filmography":"A selection of film and TV"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,caption,190,193,200,255,860),x,358,a);
        txt_draw_alpha(txt_line(TXT_COND_HERO_META,"OK to explore",224,225,230,255),x,406,a);
        return;
      }
      int ehDirector=!strcasecmp(folder->group,"Directors");
      // A colecao ja traz o banner certo: e um fundo neutro, sem lettering,
      // feito para receber o conteudo por cima. O retrato do diretor entra como
      // uma segunda camada dissolvida no lado direito — nunca como um card e
      // nunca como o backdrop de um filme conhecido.
      const char *art=folder->hero[0]?folder->hero:folder->cover;
      GLuint t=0;
      if (ehDirector) director_request(folder->title);
      if (!t && art[0]) t=tex_get_hero(art);
      if (art[0]) live_color_set(art, LIVE_COLOR_HOME);
      if(t){gfx_tex_aspect_current=tex_aspect(art);gfx_rect(r,t,modeHero,0,0,0,0,0,0,0,aArt);gfx_tex_aspect_current=0;}
      heroArtRect=r;
      float x=settings_content_x(),a=1-out2;
      TxtLine group=txt_line(TXT_COND_HERO_META,folder->group,201,206,218,255);
      txt_draw_alpha(group,x,NV_COLLECTION_HERO_GROUP_Y,a);
      if (ehDirector) {
        const char *photo=director_photo(folder->title);
        GLuint portrait=photo[0]
          ?tex_get_larg(photo,full?1280.0f:1100.0f):0;
        if (portrait) {
          // O shader conserva a proporcao vertical e dissolve as quatro bordas.
          // A largura e intencionalmente generosa para a cabeca ter a mesma
          // presenca visual do exemplo aprovado, sem parecer uma foto espremida.
          GfxRect pr=full ? (GfxRect){840.0f,-20.0f,1080.0f,1120.0f}
                           : (GfxRect){980.0f,-15.0f,940.0f,700.0f};
          gfx_tex_aspect_current=tex_aspect(photo);
          gfx_rect(pr,portrait,GFX_PORTRAIT,0,0,0,0,0,0,0,aArt);
          gfx_tex_aspect_current=0.0f;
        }
        TxtLine name=txt_line_cut(TXT_COND_TITLE1,folder->title,244,243,247,255,780);
        txt_draw_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        const char *meta=director_meta(folder->title);
        if (meta[0])
          txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,meta,201,206,218,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+92.0f,a);
        const char *con=director_known(folder->title);
        if (con[0]) {
          char line[300];
          snprintf(line,sizeof line,i18n("Known for  %s"),con);
          txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,line,220,224,233,255,780),
                             x,NV_COLLECTION_HERO_LOGO_Y+136.0f,a);
        }
        char caption[96];
        snprintf(caption, sizeof caption, i18n("%d %s · OK to explore"),
                 folder->nSources, i18n(folder->nSources == 1 ? "lista" : "listas"));
        txt_draw_alpha(txt_line_cut(TXT_COND_HERO_SIN, caption,
                                           205, 210, 221, 255, 780),
                           x, NV_COLLECTION_HERO_CAPTION_Y, a);
        return;
      }
      // As logos de colecao sao arte, nao texto rasterizado. O limite de
      // decode fica acima do tamanho desenhado para preservar nitidez quando
      // a proporcao da logo pede a altura maxima.
      const char *urlFl=(!ehDirector && folder->logo[0])
        ?hero_art_url_logo_larg(folder->logo,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):NULL;
      GLuint logo=urlFl?tex_get_larg(urlFl,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):0;
      float ap=logo?tex_aspect(urlFl):0;
      float endTitle=NV_COLLECTION_HERO_LOGO_Y+NV_COLLECTION_HERO_LOGO_MAX_H;
      if(logo&&ap>0){
        float w=NV_COLLECTION_HERO_LOGO_MAX_W,h=w/ap;
        if(h>NV_COLLECTION_HERO_LOGO_MAX_H){h=NV_COLLECTION_HERO_LOGO_MAX_H;w=h*ap;}
        gfx_rect((GfxRect){x,NV_COLLECTION_HERO_LOGO_Y,w,h},logo,
                 tex_brand_dark(urlFl)?GFX_BRAND:GFX_TEXT,
                 0,0,0,0,.96f,.97f,.98f,a);
        endTitle=NV_COLLECTION_HERO_LOGO_Y+h;
      } else {
        TxtLine name=txt_line_cut(TXT_COND_TITLE1,folder->title,241,243,247,255,700);
        txt_draw_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y,a);
        endTitle=NV_COLLECTION_HERO_LOGO_Y+name.h;
      }
      char caption[96];snprintf(caption,sizeof caption,i18n("%d %s · OK to explore"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
      float yCap=NV_COLLECTION_HERO_CAPTION_Y;
      if(ehDirector) {
        // Ficha do TMDB abaixo do nome: quem e, quando e onde nasceu, tres
        // linhas de bio e os titulos por que e conhecido. Chega em segundo
        // plano; ate chegar a legenda fica onde sempre ficou.
        director_request(folder->title);
        if(director_ready(folder->title)) {
          // O bloco comeca logo abaixo do nome e TERMINA antes do cabecalho da
          // fileira (NV_SHELF_TOP): o numero de linhas da bio e o que cede.
          // Largura 780: fica aquem do cartao da capa (que comeca em 1096).
          float yy=endTitle+30,ceiling=NV_SHELF_TOP-30,larg=780;
          const char *meta=director_meta(folder->title),*bio=director_bio(folder->title),*con=director_known(folder->title);
          float fixed=(meta[0]?38:0)+(con[0]?38:0)+34;   // meta + conhecido + legenda
          int lines=(int)((ceiling-yy-fixed-12)/31);if(lines>3)lines=3;
          if(meta[0]){txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,meta,201,206,218,255,larg),x,yy,a);yy+=38;}
          if(bio[0]&&lines>0){yy+=txt_block(TXT_COND_HERO_SIN,bio,222,225,232,x,yy,larg,31,a,lines)+12;}
          if(con[0]){char l[300];snprintf(l,sizeof l,i18n("Known for  %s"),con);
            txt_draw_alpha(txt_line_cut(TXT_COND_HERO_META,l,236,232,244,255,larg),x,yy,a);yy+=38;}
          yCap=yy;
        }
      }
      TxtLine sub=txt_line(TXT_COND_HERO_SIN,caption,205,210,221,255);txt_draw_alpha(sub,x,yCap,a);
      return;
    }
  }

  // TROCA SO COM A ARTE NOVA JA DECODIFICADA.
  //
  // O pedido e feito aqui, no desenho, porque e aqui que se sabe qual arquivo a
  // arte e (o caminho sai do catalogo, com a pasta como reserva). Enquanto o
  // cache nao devolve textura, heroCurrent nao muda e a tela segue com a arte que
  // ja estava — que e exatamente o que o dono pediu ao andar depressa.
  // NEIGHBOUR ART PRE-DECODED (1.6). Once the spotlight has rested on a title
  // for a moment, the previous and next titles' art (and logos) are asked of
  // the decoder, the side you last moved toward first. The next Left/Right then
  // finds its texture ready and switches on the same frame, instead of waiting
  // for a 1920 px decode. Only while the spotlight has focus and nothing is
  // pending, so it never competes with the switch itself; two extra hero
  // textures stay resident at most (they are refreshed every frame here, so the
  // cache keeps them, and dropped as soon as focus leaves).
  if (focusHero && heroWanted < 0 && heroCurrent >= 0) {
    static Uint32 restSince; static int restIdx = -2;
    Uint32 nowV = SDL_GetTicks();
    if (restIdx != heroCurrent) { restIdx = heroCurrent; restSince = nowV; }
    heroSetEnsure();
    int nv = heroSetN, pv = heroPosOf(heroCurrent);
    if (nv > 1 && pv >= 0 && nowV - restSince >= 350u) {
      for (int k = 0; k < 2; k++) {
        int d = k == 0 ? heroLastStep : -heroLastStep;
        int iv = heroIdxEm(((pv + d) % nv + nv) % nv);
        if (iv < 0 || iv == heroCurrent) continue;
        const char *av = art_by_identity(iv, 2);
        if (av && !tex_failed(av)) (void)tex_get_hero(av);
        const CatItem *cv = cat_item_exact(iv);
        const char *lv = cv ? hero_art_logo_session(cv) : NULL;
        if (lv) (void)tex_get_larg_any(lv, full ? NV_LOGO_HERO_FULL_MAX_W
                                                        : NV_LOGO_HERO_MAX_W);
        if (nv == 2) break;
      }
    }
  }

  if (heroWanted >= 0 && heroWanted != heroCurrent) {
    const char *artD = art_by_identity(heroWanted, 2);
    // Ausencia de arte tambem e um estado pronto: o placeholder pertence ao
    // item e pode entrar sem apagar o hero anterior primeiro.
    int artReady = !artD || tex_get_hero(artD);
    // THE LOGO DECODES ALONGSIDE THE ART (1.5.97). It was only requested once
    // the title was on screen, so it popped in a moment after the art. Asking
    // for it while the art decodes puts it on the other decode thread at the
    // same time; the switch itself does not wait for it.
    { const CatItem *cD = cat_item_exact(heroWanted);
      const char *logoD = cD ? hero_art_logo_session(cD) : NULL;
      if (logoD) (void)tex_get_larg_any(logoD, full ? NV_LOGO_HERO_FULL_MAX_W
                                                            : NV_LOGO_HERO_MAX_W); }
    // ...OU A ESPERA ESTOUROU. Ver NV_HERO_WAIT_MS em layout.h: passar do
    // prazo troca mesmo sem textura, e o heroi mostra o marcador do titulo
    // novo em vez da arte do anterior. O pedido acima ja enfileirou o decode,
    // entao a arte entra sozinha assim que chegar.
    if (!artReady && SDL_GetTicks() - heroWantedEm >= NV_HERO_WAIT_MS) {
      artReady = 1;
      heroOverflowed = 1;
    }
    if (artReady) {
      // A ESPERA REAL, medida e nao suposta. E o intervalo entre o foco parar
      // (heroWantedEm) e o heroi corresponder — que e exatamente o que o
      // relator do #21 descreve como "don't match for a moment". Sem este
      // numero, pre-buscar os vizinhos seria adivinhacao, e pre-busca custa
      // textura de 1920 (~8 MB) que pode despejar os posteres da tela.
      unsigned waited = (unsigned)(SDL_GetTicks() - heroWantedEm);
      // AMOSTRA ABSURDA NAO ENTRA NA CONTA, e a primeira quase sempre e uma.
      //
      // `heroWantedEm` e marcado quando o heroi PASSA A SER desejado, e no
      // arranque isso acontece antes de existir gente apertando tecla. Medindo
      // na LG saiu "espera 122713 ms" na amostra 1 — dois minutos de app
      // PARADO — e a media foi de 125 ms reais para 40989. Um numero desses nao
      // e espera de arte, e ele afoga justamente o dado que a medicao existe
      // para produzir. O teto de descarte e generoso de proposito: uma espera
      // real de 10 s ja seria um defeito gritante e continua sendo contada.
      if (waited > 10000u) {
        printf("[hero] %u ms sample discarded (app stopped, not a wait)\n",
               waited);
        fflush(stdout);
      } else {
        heroWaitN++;
        heroWaitSum += waited;
        if (waited > heroWaitWorst) heroWaitWorst = waited;
        if (heroOverflowed) heroWaitOverflows++;
        printf("[hero] wait %u ms%s hash=%08lx | n=%d mean=%u worst=%u overflows=%d\n",
               waited, heroOverflowed ? " (OVERFLOWED, no art)" : "",
               tex_hash_public(artD),
               heroWaitN, (unsigned)(heroWaitSum / (unsigned)heroWaitN),
               heroWaitWorst, heroWaitOverflows);
      }
      fflush(stdout);
      // O NUMERO ACIMA NAO MEDE A DEMORA, MEDE O NOSSO PRAZO.
      //
      // A espera e interrompida em NV_HERO_WAIT_MS (400), entao ela NUNCA
      // passa muito de 400 — o relator do #21 mandou "media=412 pior=426
      // estouros=5" em n=6, que lido de fora parece "410 ms de demora" e na
      // verdade quer dizer "estourou todas as vezes, e nao sei por quanto".
      // Com esse numero nao da para saber se a arte chega aos 450 ms ou aos 4 s,
      // e as duas pedem conserto diferente.
      //
      // Por isso o item que estourou continua sendo cronometrado DEPOIS da
      // troca, ate a textura existir de verdade (ver heroLateItem abaixo).
      if (heroOverflowed) { heroLateItem = heroWanted; heroLateEm = heroWantedEm; }
      heroOverflowed = 0;
      heroPrev = heroCurrent;
      heroCurrent = heroWanted;
      heroWanted = -1;
      heroLeaves = (motionReduced || !artD) ? 0.0f : 1.0f;
      heroEnters = (motionReduced || !artD) ? 1.0f : 0.0f;
      heroSwapEm = SDL_GetTicks() + NV_HERO_INTERVAL_MS;
    }
  }

  const CatItem *ci = cat_item_exact(heroCurrent);
  const char *titleLocal = NULL, *synopsisLocal = NULL;
  home_local_get(ci, &titleLocal, &synopsisLocal);
  const char *artA = art_by_identity(heroCurrent, 2);
  // COR VIVA: o titulo do destaque e quem manda na cor da home. heroCurrent so
  // troca quando a arte nova ja decodificou (acima), entao a cor chega junto
  // com a arte, e corviva ainda espera 150 ms parado antes de mudar.
  if (artA) live_color_set(artA, LIVE_COLOR_HOME);
  const CatItem *cAnt = cat_item_exact(heroPrev);
  const char *artB = art_by_identity(heroPrev, 2);
  // Teto de 1920: o hero ocupa a tela e a 960 saia esticado ao dobro.
  // O ANTERIOR so e pedido ENQUANTO a mistura acontece. Estava sendo pedido em
  // TODO quadro, mesmo com a troca ja terminada, quando ele nao e desenhado: se o
  // cache ja o tinha despejado, o pedido o trazia de volta — uma textura de
  // 1920 (~8 MB) re-decodificada para NAO ser desenhada, empurrando os posteres
  // visiveis para fora do orcamento.
  GLuint tAnt = (heroLeaves > 0.0f && artB) ? tex_get_hero(artB) : 0;
  // Pedir a nova JA, durante o esvanecimento: e este pedido que enfileira o
  // decode, e e por isso que o vazio dura o tempo do carregamento e nao mais.
  GLuint tAtu = artA ? tex_get_hero(artA) : 0;
  // A ARTE ATRASADA CHEGOU — e so agora da para dizer quanto ela demorou.
  if (heroLateItem >= 0) {
    if (heroLateItem != heroCurrent) {
      // O foco andou de novo antes de a arte chegar. Cronometrar ate aqui
      // mediria a paciencia de quem esta com o controle, nao o decode.
      heroLateItem = -1;
    } else if (tAtu) {
      printf("[hero] late art arrived in %u ms (deadline is %d) hash=%08lx\n",
             (unsigned)(SDL_GetTicks() - heroLateEm), NV_HERO_WAIT_MS,
             tex_hash_public(artA));
      fflush(stdout);
      heroLateItem = -1;
    }
  }
  // TRAILER TOCANDO ATRAS DO CANVAS no lugar da arte: furo no retangulo do
  // hero, a arte se apaga por cima dele (heroTrailerFade) e as rampas do
  // hero ficam como veu com alpha, para o texto seguir apoiado no mesmo
  // escuro. So no hero de titulo (colecao e social nao chegam aqui com
  // trailer: ver home_trailer_step).
  float aTrailer = (heroTrailerFade > 0.005f && heroTrailerItem == heroCurrent) ? heroTrailerFade : 0.0f;
  if (aTrailer > 0.0f) {
    GfxRect hole = r;
    if (hole.y + hole.h > NV_SCREEN_H) hole.h = NV_SCREEN_H - hole.y;
    gfx_hole(hole);
    aArt *= (1.0f - aTrailer);
  }
  if (tAnt) {
    // Esvanecimento com aceleracao e desaceleracao: o medido fica ~25% do
    // percurso quase parado no comeco, entao rampa reta le como corte na saida.
    (void)drawArtHero(r, modeHero, cAnt, artB,
                          anim_smooth(heroLeaves) * aArt);
  } else if (heroLeaves > 0.0f) {
    drawPlaceholderHero(r, cAnt, anim_smooth(heroLeaves) * aArt, 0);
  }
  if (tAtu && heroEnters > 0.0f) {
    // Ease OUT: the new art is visible from the first frames of the fade.
    float e = 1.0f - (1.0f - heroEnters) * (1.0f - heroEnters);
    (void)drawArtHero(r, modeHero, ci, artA, e * aArt);
  } else if (!tAtu && aTrailer <= 0.0f) {
    // ESPERANDO quando ha caminho de arte e ela ainda nao decodificou; ausente
    // quando o titulo nao tem arte nenhuma para pedir.
    drawPlaceholderHero(r, ci,
                           aArt * (heroEnters > 0.0f ? 1.0f : heroEnters),
                           artA != NULL && artA[0] != 0);
  }
  // SEM VEU SOBRE O TRAILER (dono, 20/09/2026: "quando tocar o trailer do
  // hero tirar o overlay, so voltar quando tiver so a arte"): as rampas vao
  // embora junto com a arte e voltam com ela.
  gfx_tex_aspect_current = 0.0f;
  heroArtRect = r;

  float aText = 1.0f - out2;
  float descentCopy = out2 * NV_SCREEN_H * 0.06f;
  if (aText <= 0.004f) return;

  // BLOCO DE TEXTO DO HERO — transcrito do CSS do app web, nao deduzido de
  // captura. `.home-modern-hero-copy` e um flex column com justify-content
  // flex-end e gap 16, ancorado numa base fixa; os filhos, na ordem:
  //   .home-hero-brand         caixa do logo, 440x200, arte no topo-esquerda
  //   .home-modern-hero-meta-line   21/500 #b3b3b3, tokens separados por •
  //   .home-modern-hero-secondary   18/600 branco 88%, com selos e o IMDb
  //   .home-hero-description        22/400 branco, largura 560, leading 30
  // Cada bloco vazio some (`.is-empty { display: none }`), e e por isso que a
  // altura do conjunto muda de titulo para titulo — nao por posicao absoluta.
  //
  // O conteudo de cada linha vem de buildModernHeroPresentation
  // (homeScreen.js:2497), que separa o caso "continuar assistindo" do resto.
  int contHero = (ci && ((ci->progress > 0 && ci->remainingMin > 0) ||
                         (ci->posSec > 0 && ci->remainingMin <= 0)));
  int followHero = (ci && ci->progress == 0 && (trakt_e_a_follow(ci->imdb) || simkl_e_a_follow(ci->imdb)));

  // Linha de meta. No web sao tokens juntados por "•"; ci->genero ja chega
  // como "Filme · Terror", que e o par (tipo, primeiro genero) do web.
  char metaLine[288];
  metaLine[0] = 0;
  // DOIS CASOS, DUAS FRASES (dono, 20/09/2026): "A SEGUIR" e o PROXIMO
  // episodio, que so faz sentido quando o anterior terminou; quem parou no
  // meio "continua de onde parou". Os dois dizem QUAL episodio — o item de
  // "a seguir" ja carrega temporada/episodio do proximo (trakt.c) — e o nome
  // dele quando o catalogo tem.
  if ((contHero || followHero) && ci->season > 0) {
    char cab[192];
    snprintf(cab, sizeof cab, "S%d E%d%s%s", ci->season, ci->episode2,
             ci->nameEpisode[0] ? "  \xc2\xb7  " : "", ci->nameEpisode);
    snprintf(metaLine, sizeof metaLine, "%s%s%s", cab,
             (ci->genre_name[0] ? "  \xc2\xb7  " : ""), ci->genre_name);
  } else if (ci && ci->genre_name[0]) {
    snprintf(metaLine, sizeof metaLine, "%s", ci->genre_name);
  }
  if (ci && ci->meta[0]) {
    size_t n = strlen(metaLine);
    snprintf(metaLine + n, sizeof metaLine - n, "%s%s",
             n ? "   \xe2\x80\xa2   " : "", ci->meta);
  }

  // Linha secundaria: destaque de progresso, selos e a nota do IMDb. O web so
  // mostra o IMDb aqui quando ja existe destaque ou selo (showImdbSecondary);
  // no outro caso ele vai para o fim da linha de meta.
  char highlight[64];
  highlight[0] = 0;
  if (contHero && ci->remainingMin > 0)
    snprintf(highlight, sizeof highlight, i18n("CONTINUAR DE ONDE PAROU  \xc2\xb7  %d MIN"),
             ci->remainingMin);
  else if (contHero)
    snprintf(highlight, sizeof highlight, "%s  \xc2\xb7  %d:%02d",
             !settings_lang_english() ? "CONTINUE WHERE YOU LEFT OFF" : "RESUME PLAYBACK",
             (int)ci->posSec / 60, (int)ci->posSec % 60);
  else if (followHero) {
    // O FUTURO DIZ QUANDO (issue #127): "ESTREIA 21 OUT", nao o "A SEGUIR" do
    // episodio que ja pode tocar. Mesma decisao e mesma data do card
    // (resume.c), para os dois nao discordarem.
    char when[32];
    if (cwo_e_future(ci->imdb) &&
        cwo_data_short(cwo_premiere(ci->imdb), (long long)time(NULL) * 1000LL,
                       settings_lang_english(), 1, when, sizeof when))
      snprintf(highlight, sizeof highlight, i18n("AIRS %s"), when);
    else snprintf(highlight, sizeof highlight, "%s", i18n("UP NEXT"));
  }
  const char *badge = (ci && ci->age_rating[0] && !contHero && !followHero) ? ci->age_rating : NULL;
  char rating[8];
  rating[0] = 0;
  // No catalog rating (e.g. a Continue watching card built from progress alone):
  // IMDb's own, same source as the episode rating below.
  int ratingShow = (!ci || !badge_imdb_visible()) ? 0 : imdb_ep_rating_item(ci);
  if (ratingShow > 0) snprintf(rating, sizeof rating, "%.1f", ratingShow / 10.0f);
  // The episode the hero talks about ("S6 E6 · ...") gets its own IMDb rating.
  // Any item that IS an episode (Continue watching, up next) — not only the
  // two "resume"/"up next" phrasings: Roro saw the show's rating alone there.
  int ratingEp = (ci && ci->season > 0 && ci->episode2 > 0 && badge_imdb_visible())
               ? imdb_ep_rating(ci->imdb, ci->season, ci->episode2) : 0;
  int hasSec = (highlight[0] || badge || rating[0] || ratingEp > 0);

  const char *synopsis = synopsisLocal ? synopsisLocal :
                        (ci && ci->synopsis[0]) ? ci->synopsis : "";

  // --- empilhamento de baixo para cima, como o flex-end do CSS ---
  //
  // O BLOCO DESCE JUNTO COM AS FILEIRAS. Pedido do dono: "deixar as informacoes
  // mais para baixo e subir so quando descer para a fileira". Ele nao ganha uma
  // animacao propria: anda exatamente o que `scrollY` empurrou, entao a
  // distancia entre a ultima linha do texto e o titulo da primeira fileira e a
  // mesma nos dois estados — e nao ha duas molas para descasar.
  //
  // A RESERVA e o que impede o botao de cair em cima do titulo da fileira. O
  // bloco e ancorado pela BASE (flex-end), entao pendurar o botao abaixo dele
  // sem descontar a altura seria desenhar 94px para dentro do espaco da fileira
  // — e a colisao so apareceria no estado empurrado, que e justamente o que a
  // foto do sofa mostra primeiro.
  float pushes = scrollY < 0.0f ? -scrollY : 0.0f;
  float aButton = anim_clamp(pushes / NV_HOME_HERO_PUSHES, 0.0f, 1.0f);
  float fallbackButton = aButton * (NV_HOME_HERO_BUTTON_GAP + NV_HERO_BUTTON_H + 24.0f);
  float base = NV_SHELF_TOP - NV_HERO_COPY_GAP + descentCopy
             + pushes - fallbackButton;
  float hSin = synopsis[0] ? txt_block(TXT_COND_HERO_SIN, synopsis, 255, 255, 255, -1, 0,
                                      NV_HERO_SIN_W, NV_LD_HERO_SIN, 0.0f, 3)
                          : 0.0f;
  float ySin  = base - hSin;
  float ySec  = hasSec ? (ySin - (synopsis[0] ? NV_HERO_COPY_LINE : 0.0f)
                          - NV_LD_HERO_SEC) : ySin;
  float yMeta = ySec - ((hasSec || synopsis[0]) ? NV_HERO_COPY_LINE : 0.0f)
                - (metaLine[0] ? NV_LD_HERO_META : 0.0f);
  float logoY = yMeta - NV_HERO_COPY_LINE - NV_LOGO_HERO_H;
  float x = settings_content_x();

  // Logo do titulo, ou o nome em texto quando nao ha logo
  // (.home-hero-title-text, 56/600 no modern — nao os 76 do TXT_TITLE1).
  // O catalogo guarda o logo do TMDB em `original` (4127 px de largura medidos
  // na C9, 1,3 a 1,6 s de decodificacao) e aqui ele nunca passa de
  // NV_LOGO_HERO_FULL_MAX_W. A politica de tamanho e a mesma do fundo e mora
  // em hero_art.c; url que nao e do TMDB passa intacta.
  // Só o logo do hero fixa a seleção da sessão. Os cards vizinhos consultam a
  // seleção, mas não podem substituir a identidade que está na tela grande.
  // Durante a abertura/saída do detalhe a Home ainda pode ser desenhada por
  // baixo do backdrop. Nesse intervalo o item do hero pode ser A enquanto a
  // sessão ativa já é B; observar A ali sobrescreveria o snapshot de B antes
  // do primeiro frame do detalhe. A leitura simples mantém A no plano de
  // fundo, e a observação volta a ser permitida quando a Home recupera o
  // primeiro plano.
  const char *urlLogo = ci ? ((detail_is_open() || player_is_open())
                              ? hero_art_logo_session(ci)
                              : hero_art_logo_session_observe(ci)) : NULL;
  float maxWLogo = full ? NV_LOGO_HERO_FULL_MAX_W : NV_LOGO_HERO_MAX_W;
  // Durante a promoção para o hero, entregar a textura menor já pronta evita
  // um quadro vazio; o cache continua reprocessando para o teto final.
  // Se o TMDB traduziu o nome, o logo antigo (normalmente em ingles) nao
  // pode continuar cobrindo a traducao. O nome vira texto ate haver uma arte
  // localizada para este mesmo item.
  int nameTranslated = titleLocal && ci && strcmp(titleLocal, ci->title_text);
  GLuint tlogo = (urlLogo && !nameTranslated)
                   ? tex_get_larg_any(urlLogo, maxWLogo) : 0;
  // COR VIVA: o logo do mesmo titulo do destaque ("Cor da logo").
  if (urlLogo) live_color_set_logo(urlLogo, LIVE_COLOR_HOME);
  // Igual ao detalhe: nome escrito so quando nao ha logo ou o cache ja falhou.
  // Antes, qualquer decode pendente caia no ramo de texto — ao voltar do
  // detalhe (catalogo com url nova do TMDB) parecia "sumiu a arte do titulo".
  int showsNameLogo = nameTranslated ||
                       (!tlogo && (!urlLogo || tex_failed(urlLogo)));
  if (tlogo) {
    float ap = tex_aspect(urlLogo);
    if (ap <= 0.0f) ap = 4.0f;
    float hTitle = NV_LOGO_HERO_H, wTitle = hTitle * ap;
    if (wTitle > maxWLogo) { wTitle = maxWLogo; hTitle = wTitle / ap; }
    // object-position: left top — a arte encosta no TOPO da caixa.
    GfxRect rl = { x, logoY, wTitle, hTitle };
    gfx_tex_aspect_current = 0.0f;
    // Logo escuro vira branco. Mesma regra da tela de detalhe: o TMDB nao marca
    // claro/escuro, entao a decisao sai da luminancia MEDIDA (tex_luminance).
    // Logo claro ou colorido passa intacto; -1 (ainda carregando) nao tinge.
    { GfxMode m = tex_brand_dark(urlLogo) ? GFX_BRAND : GFX_TEXT;
      // O LOGO DO TITULO acompanha a ARTE, nao o texto. MEDIDO: 205 ms depois
      // da tecla a arte antiga ainda estava a 85% e o logo JA tinha sumido por
      // inteiro; ele so reaparece no mesmo quadro em que a arte nova entra.
      gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aText * heroEnters); }
  } else if (showsNameLogo) {
    // .legacy-webos .home-hero-title-text: 76px (components.css:19164), nao os
    // 56 do tema padrao.
    // Sem titulo NAO se inventa titulo. Aqui havia uma lista de demonstracao
    // ("Ruptura", "Silo", "Shrinking"...) que preenchia o hero com o nome de
    // outra serie quando o item ainda nao tinha nome — indistinguivel de dado
    // real para quem olha a tela. Mesma familia do elenco e da classificacao
    // que ja sairam do detalhe. Sem nome, o hero fica so com a arte, que ja
    // basta, e o texto aparece quando o dado chegar.
    const char *name_str = titleLocal ? titleLocal : (ci ? ci->title_text : "");
    if (name_str[0]) {
      TxtLine ttl = txt_line_cut(TXT_COND_TITLE1, name_str, 255, 255, 255, 255,
                                    maxWLogo);
      txt_draw_alpha(ttl, x, logoY + NV_LOGO_HERO_H - (float)ttl.h,
                         aText);
    }
  }

  if (metaLine[0]) {
    float badgeW=ci?badges_draw(badges_provider(ci->provName),x,yMeta,150,24,aText):0;
    TxtLine lm = txt_line_cut(TXT_COND_HERO_META, metaLine, 179, 179, 179, 255,
                                  NV_HERO_SIN_W-badgeW);
    // META E SINOPSE TROCAM NA HORA, sem esvanecer com a arte. MEDIDO: no
    // quadro a 205 ms, com a arte antiga ainda a 85%, a linha de meta e a
    // sinopse ja eram as do titulo NOVO, com o texto opaco. Multiplicar por um
    // alfa de troca aqui era invencao nossa — e, com o rasterizador fazendo 2
    // linhas por quadro (text.c:40), esvanecer texto que ainda esta assentando
    // e o pior caso possivel.
    txt_draw_alpha(lm, x+badgeW, yMeta, aText);
  }

  if (hasSec) {
    float cx = x;
    float a = aText;
    if (highlight[0]) {
      // .home-modern-hero-highlight: branco cheio, peso 600, tracking 0.04em.
      cx += txt_tracking(TXT_COND_HERO_SEC, highlight, 255, 255, 255, cx, ySec, a,
                         NV_FT_HERO_SEC * 0.04f);
      cx += 14.0f;
    }
    if (badge) {
      // O mesmo selo de 28 px da aba Salvos e do detalhe; classificacao nao
      // ganha uma caixa vermelha propria em cada superficie.
      float bw = badge_width(badge);
      if (cx + bw <= x + NV_HERO_SIN_W)
        cx += badge_draw(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                             badge, BADGE_NEUTRAL, a) + 14.0f;
    }
    if (rating[0] && ratingShow > 0) {
      float bw = badge_imdb_width(ratingShow);
      if (cx + bw <= x + NV_HERO_SIN_W)
        cx += badge_imdb(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f,
                         ratingShow, 0, a) + 14.0f;
    }
    if (ratingEp > 0) {
      char et[24];
      float bw;
      badge_imdb_ep_tag(et, sizeof et, ci->season, ci->episode2);
      bw = badge_imdb_ep_width(et, ratingEp);
      // Wider than the synopsis: "CONTINUE WHERE YOU LEFT OFF · 27 MIN" plus
      // the show's badge already fill most of its 640 px.
      if (cx + bw <= x + NV_HERO_SIN_W + 360.0f)
        badge_imdb_ep(cx, ySec + (NV_LD_HERO_SEC - BADGE_H) * 0.5f, et, ratingEp, 0, a);
    }
  }

  if (synopsis[0])
    txt_block(TXT_COND_HERO_SIN, synopsis, 255, 255, 255, x, ySin, NV_HERO_SIN_W,
              NV_LD_HERO_SIN, aText, 3);

  // O BOTAO E A POSICAO, que so existem enquanto o destaque tem o foco.
  //
  // A opacidade vem da ROLAGEM, e nao de uma mola propria: `scrollY` ja e
  // negativo na medida exata do empurrao das fileiras, entao o botao aparece e
  // some EXATAMENTE junto com o movimento que o trouxe. Duas molas para o mesmo
  // gesto descasariam, e o olho le descasamento como defeito.
  { int n = heroNList();
    if (aButton > 0.004f && n > 0) {
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      // OK ABRE A PAGINA DO TITULO — e o rotulo diz isso. "Reproduzir" seria a
      // promessa de comecar o filme, e quem aperta acaba numa pagina: o rotulo
      // tem de descrever o que a tecla FAZ, nao o que seria bonito escrever.
      // A Continue watching title gets RESUME, with the play mark: here the
      // button does start playback (same path as OK on the row's card).
      int resumes = heroEhResumed(heroIntent());
      char rotRet[64];
      const CatItem *cr = resumes ? cat_item(heroIntent()) : NULL;
      if (cr && !strcmp(cr->kind, "series") && cr->season > 0 && cr->episode2 > 0)
        snprintf(rotRet, sizeof rotRet, i18n("Resume S%dE%d"), cr->season, cr->episode2);
      else
        snprintf(rotRet, sizeof rotRet, "%s", i18n("Resume"));
      const char *rot = resumes ? rotRet : i18n("View title");
      int tb = settings_ink_focus();
      TxtLine lb = txt_line(TXT_COND_CALLOUT, rot, tb, tb, tb, 255);
      float bh = NV_HERO_BUTTON_H;
      float ic = resumes ? 30.0f : 0.0f;
      float bw = lb.w + 96.0f + (resumes ? ic + 12.0f : 0.0f);
      float by = base + NV_HOME_HERO_BUTTON_GAP;
      GfxRect bt = { x, by, bw, bh };
      // Brilho difuso por tras do botao (0,9x a altura de folga, alpha 0,35):
      // a luz da pilula em foco do menu lateral (21/09/2026). Uma mancha de
      // ~450x160 px sobre a arte do hero — 0,035 tela, o unico acrescimo de
      // preenchimento da home nesta cara nova.
      { GfxRect light = { bt.x - bh * 0.9f, bt.y - bh * 0.9f, bw + bh * 1.8f, bh * 2.8f };
        gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * aButton); }
      // Raio = metade da ALTURA: o raio do gfx_color e fracao da altura do
      // retangulo, entao 0,5 e a pilula exata em qualquer largura.
      gfx_color(bt, 0.5f, ar, ag, ab, aButton);
      // O TRIANGULO DE REPRODUZIR NAO ENTRA AQUI. Ele e a marca universal de
      // "comeca agora" e este botao nao comeca nada; desenha-lo seria a mesma
      // mentira do rotulo, so que em forma.
      if (resumes) {
        float c = tb / 255.0f;
        float gx = x + (bw - lb.w - ic - 12.0f) * 0.5f;
        gfx_icon((GfxRect){ gx, by + (bh - ic) * 0.5f, ic, ic }, "plr_play_fill", c, c, c, aButton);
        txt_draw_alpha(lb, gx + ic + 12.0f, by + (bh - lb.h) * 0.5f, aButton);
      } else
      txt_draw_alpha(lb, x + (bw - lb.w) * 0.5f, by + (bh - lb.h) * 0.5f,
                         aButton);

      if (settings_style16() && n > 1 && n <= 16) {
        // 1.6: PAGE DOTS instead of "2 / 10" — the current title is a short
        // pill, the others small dots. Left/Right still move through them.
        // Each dot's width and brightness come from its spring (pointA), in
        // sub-pixel steps: the pill stretches toward the new title while the
        // old one shrinks back to a dot, so the strip glides instead of jumping.
        float dx = x + bw + 32.0f, dy = by + bh * 0.5f - 5.0f;
        for (int i = 0; i < n; i++) {
          float e = pointA[i] < 0.0f ? 0.0f : pointA[i] > 1.0f ? 1.0f : pointA[i];
          float dw = 10.0f + 20.0f * e;
          gfx_color((GfxRect){ dx, dy, dw, 10.0f }, 0.5f, 1, 1, 1,
                  aButton * (0.32f + 0.63f * e));
          dx += dw + 10.0f;
        }
      } else { char pos[24];
        int p = heroPosOf(heroIntent());
        snprintf(pos, sizeof pos, "%d / %d", (p < 0 ? 0 : p) + 1, n);
        TxtLine lp = txt_line(TXT_COND_HERO_META, pos, 196, 199, 208, 255);
        txt_draw_alpha(lp, x + bw + 28.0f, by + (bh - lp.h) * 0.5f,
                           aButton * 0.92f); }

      // CONTINUIDADE DA ABERTURA: a pagina de titulo cresce a partir do
      // retangulo que o item ocupava. Com o foco no destaque esse retangulo e a
      // arte do proprio destaque, e sem isto o OK abriria o ULTIMO card que
      // recebeu foco — o titulo errado, com a animacao vindo de fora da tela.
      if (focusHero && ci) {
        itemFocus.idx_ = heroCurrent;
        itemFocus.rect   = heroArtRect;
        itemFocus.art_img   = artOfItem(ci, NULL);
        itemFocus.title_text = ci->title_text;
        itemFocus.genre_name = ci->genre_name;
        itemFocus.meta   = ci->meta;
        hasItemFocus = 1;
      }
    } }
}

// Fundo CINZA, e so. Eu tinha posto aqui a arte do titulo em destaque
// desfocada, achando que era isso o "cinza do Apple TV" — mas o efeito era o
// oposto do pedido: a arte do hero subia e saia normalmente, e a copia
// desfocada dela continuava no fundo, dando a impressao de que a imagem nunca
// tinha subido. Fundo neutro nao compete com nada.
static void drawBg(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // A tela ja foi limpa com ESTA MESMA COR por glClearColor/glClear em
  // main.c antes de app_draw. Pintar por cima era uma camada de tela
  // cheia jogada fora por quadro — e o custo dominante nesta GPU e fill
  // rate (gfx.c registra que DUAS camadas de tela cheia derrubavam a
  // Mali-G71 para ~40fps). Nao repor sem antes mudar a cor do clear.
  (void)screen;
}

// PONTEIRO (#99). Poe o foco pelas MESMAS variaveis que as setas mexem em
// home_event — fileira, coluna e a memoria de coluna da fileira —, com os
// mesmos efeitos colaterais de uma tecla (relogio do destaque, pergunta de
// sair desarmada). O OK do clique chega depois, pelo caminho de sempre.
static void pointerCard(int r, int c) {
  if (r < 0 || r >= nRows || c < 0 || c >= focus.nColumns[r]) return;
  focusHero = 0;
  focus.row = r; focus.column = c; focus.columnRemembered[r] = c;
  heroUltKey = SDL_GetTicks();
  quitAskedEm = 0;
}
static void pointerHero(int a, int b) {
  (void)a; (void)b;
  focusHero = 1;
  heroUltKey = SDL_GetTicks();
  quitAskedEm = 0;
}
// So a parte VISIVEL do card: acima do viewport das fileiras (o gfx_crop
// de home_draw) o card esta cortado e por baixo mora o destaque.
static void targetCard(float x, float y, float w, float h, int r, int c) {
  float top = NV_SHELF_TOP - 96;
  if (!pointer_active()) return;
  if (y < top) { h -= top - y; y = top; }
  pointer_target(x, y, w, h, pointerCard, NULL, r, c);
}

// AVAILABILITY BADGES, PER ROW. A row shows them only when every one of its
// first NV_AVAIL_COLUMNS cards has an answer (avail_answered), and then all at
// once with a 320 ms fade. Checked at most every 300 ms per row while it is
// not ready; once ready it stays ready until the row itself changes (key).
#define NV_AVAIL_COLUMNS 25
static float lineAvailAlpha(int r, Uint32 now) {
  static Uint32 ready[MAX_ROW], checked[MAX_ROW];
  static char view[MAX_ROW][192];
  if (r < 0 || r >= MAX_ROW) return 0.0f;
  if (strcmp(view[r], rows[r].key2)) {
    snprintf(view[r], sizeof view[r], "%s", rows[r].key2);
    ready[r] = 0; checked[r] = 0;
  }
  if (!ready[r] && (!checked[r] || now - checked[r] >= 300u)) {
    int n = rows[r].n < NV_AVAIL_COLUMNS ? rows[r].n : NV_AVAIL_COLUMNS, all = n > 0;
    checked[r] = now | 1u;
    for (int c = 0; c < n && all; c++)
      all = avail_answered(cat_item_exact(rowItemIndex(&rows[r], c)));
    if (all) ready[r] = now | 1u;
  }
  if (!ready[r]) return 0.0f;
  { float t = (float)(now - ready[r]) / 320.0f;
    return t >= 1.0f ? 1.0f : t < 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t); }
}

// UPPERCASE that keeps accents (the Agenda screen's rule, schedule_ui.c maiusc).
static void agUpper(char *dst, size_t size, const char *s) {
  size_t i = 0, o = 0;
  if (!size) return;
  dst[0] = 0;
  if (!s) return;
  while (s[i] && o + 3 < size) {
    unsigned char c = (unsigned char)s[i];
    if (c == 0xC3 && (unsigned char)s[i + 1] >= 0xA0 && (unsigned char)s[i + 1] <= 0xBE) {
      dst[o++] = (char)0xC3; dst[o++] = (char)((unsigned char)s[i + 1] - 0x20);
      i += 2; continue;
    }
    dst[o++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : (char)c;
    i++;
  }
  dst[o] = 0;
}

// "TODAY", "TOMORROW", "WED 9": the day marker of the timeline, spaced caps
// like the Agenda screen's labels. Returns 1 for today (drawn in calendar red).
static int agLabelDay(const char *iso, char *dst, size_t size) {
  char no[24];
  int d = schedule_days(iso);
  dst[0] = 0;
  if (!iso || !iso[0]) { agUpper(dst, size, i18n("No date announced")); return 0; }
  if (d == 0) { agUpper(dst, size, i18n("TODAY")); return 1; }
  if (d == 1) { agUpper(dst, size, i18n("amanh\xc3\xa3")); return 0; }
  agUpper(no, sizeof no, i18n(schedule_week_name(schedule_week(iso))));
  if (d >= 7) {
    // A week or more away the weekday alone is ambiguous: add the month,
    // abbreviated to its first three letters ("SAT 20 FEB").
    char month[48];
    agUpper(month, sizeof month, i18n(schedule_month_name(schedule_month(iso))));
    if (strlen(month) > 3) month[3] = 0;
    snprintf(dst, size, "%s %d %s", no, schedule_day(iso), month);
  } else snprintf(dst, size, "%s %d", no, schedule_day(iso));
  return 0;
}

// Left edge of card c of row r this frame, the same arithmetic as the card
// loop (scroll plus the push of an open card before it).
static float agCardX(int r, int c, float lw, float step) {
  float x = settings_content_x() + c * step - scrollX[r];
  return x + pushesExp(r, c, lw, heightRow(r));
}

// THE TIMELINE STRIP of the Schedule row, `topo` = top of the strip:
//
//   TODAY                       TOMORROW
//   o 21:00 · S2E4 ---------    o 03:00 · S1E8 ---------   o S3E1 ----
//   [poster]                    [poster]                   [poster]
//
// One node per card at its left edge, the time (when Trakt gave it) and the
// episode beside it, and a hairline axis joining the nodes. The day label sits
// over the first card of each day; the current day's label sticks to the left
// edge while its first card has scrolled away. Today is calendar red, the
// same red as the Agenda screen's HOJE. Focus never flips: the focused card's
// node and text ease in with its spring (ui-smoothness rule).
#define AG_RED_R 0.898f
#define AG_RED_G 0.224f
#define AG_RED_B 0.208f
// Day label with its dark pill; today in calendar red.
static void agDayLabel(const char *iso, float x, float top, float a) {
  char rot[64];
  int red = agLabelDay(iso, rot, sizeof rot);
  TxtLine med = txt_line(TXT_COND_CAPTION2, rot, 255, 255, 255, 255);
  float w = med.w + 2.2f * (float)strlen(rot);
  gfx_color((GfxRect){ x - 8.0f, top - 4.0f, w + 16.0f, med.h + 8.0f }, 0.5f,
          0.04f, 0.045f, 0.055f, 0.55f * a);
  if (red) txt_tracking(TXT_COND_CAPTION2, rot, 239, 83, 80, x, top, a, 2.2f);
  else txt_tracking(TXT_COND_CAPTION2, rot, 222, 225, 231, x, top, a, 2.2f);
}

static void drawTrackSchedule(int r, float top, float lw, float step) {
  const Row *f = &rows[r];
  float x0 = settings_content_x();
  float xDir = (float)NV_SCREEN_W;
  float yAxis = top + AG_TRACK_AXIS;
  int c, firstVis = -1;
  if (f->n < 1) {
    const char *msg = schedule_n() < 1
      ? "Follow shows or movies (My list or Continue watching) to see what's coming up here."
      : schedule_updating() ? "Looking up the next episode dates…"
      : "No episodes scheduled.";
    TxtLine t = txt_line(TXT_COND_HERO_META, i18n(msg), 200, 203, 210, 255);
    gfx_color((GfxRect){ x0 - 14.0f, top + 4.0f, t.w + 28.0f, t.h + 16.0f }, 0.5f,
            0.04f, 0.045f, 0.055f, 0.55f);
    txt_draw(t, x0, top + 12.0f);
    return;
  }
  for (c = 0; c < f->n; c++) {
    float x = agCardX(r, c, lw, step);
    float xNext = c + 1 < f->n ? agCardX(r, c + 1, lw, step) : xDir + 40.0f;
    float fo = *cardFocus(r, c);
    int today = schedule_days(f->agDay[c]) == 0;
    int newDay = c == 0 || strcmp(f->agDay[c], f->agDay[c - 1]);
    float endTxt;
    char rot[64], ep[32];
    if (xNext < x0 - 60.0f || x > xDir) continue;
    if (firstVis < 0 && x + lw > x0 - 8.0f) firstVis = c;
    // Time and episode, right of the node.
    rot[0] = 0;
    if (f->agInst[c] > 0) {
      time_t t = (time_t)f->agInst[c];
      struct tm lt;
      if (localtime_r(&t, &lt)) strftime(rot, sizeof rot, "%H:%M", &lt);
    }
    ep[0] = 0;
    if (f->agMovie[c]) {
      // A movie: which release the day is ("In theaters", "Streaming").
      const char *l = f->agLanc[c] == AG_LANC_CINEMA ? "Theaters"
                    : f->agLanc[c] == AG_LANC_DIGITAL ? "Streaming"
                    : f->agLanc[c] == AG_LANC_EM_POSTER ? "In theaters"
                    : f->agSit[c] == AG_PRODUCTION ? "In production" : "Filme";
      snprintf(ep, sizeof ep, "%s", i18n(l));
    } else if (f->agT[c] > 0 && f->agE[c] > 0)
      snprintf(ep, sizeof ep, i18n("S%dE%d"), f->agT[c], f->agE[c]);
    else if (!f->agDay[c][0]) {
      // No date: the series' status, as the Schedule tab's station says it.
      const char *sit = f->agSit[c] == AG_FINISHED ? "Ended"
                      : f->agSit[c] == AG_CANCELLED ? "Cancelled"
                      : f->agSit[c] == AG_PRODUCTION ? "In production" : "No date";
      snprintf(ep, sizeof ep, "%s", i18n(sit));
    }
    // A dark pill behind node and text, the same veil as the row counter: the
    // strip runs over the hero art, and grey text on a bright frame vanishes.
    { TxtLine lh = rot[0] ? txt_line(TXT_COND_HERO_META, rot, 245, 246, 249, 255) : (TxtLine){0};
      TxtLine le = ep[0] ? txt_line(TXT_COND_HERO_META, ep, 176, 180, 190, 255) : (TxtLine){0};
      float wTxt = (rot[0] ? lh.w : 0.0f) + (rot[0] && ep[0] ? 10.0f : 0.0f) + (ep[0] ? le.w : 0.0f);
      float tx = x + 22.0f;
      gfx_color((GfxRect){ x - 8.0f, yAxis - 17.0f, 30.0f + wTxt + 14.0f, 34.0f }, 0.5f,
              0.04f, 0.045f, 0.055f, 0.55f);
      // Node: a dot, larger at the start of a day, eased up with focus.
      { float size = (newDay ? 13.0f : 9.0f) + 4.0f * fo;
        GfxRect no = { x + 7.0f - size * 0.5f, yAxis - size * 0.5f, size, size };
        if (today) gfx_color(no, 0.5f, AG_RED_R, AG_RED_G, AG_RED_B, 1.0f);
        else gfx_color(no, 0.5f, 1.0f, 1.0f, 1.0f, 0.6f + 0.4f * fo); }
      if (rot[0]) { txt_draw_alpha(lh, tx, yAxis - lh.h * 0.5f, 0.8f + 0.2f * fo); tx += lh.w + 10.0f; }
      if (ep[0])  { txt_draw_alpha(le, tx, yAxis - le.h * 0.5f, 0.85f + 0.15f * fo); tx += le.w; }
      endTxt = tx + 14.0f; }
    // Axis to the next node.
    { float a = endTxt + 4.0f, b = xNext - 6.0f;
      if (b > xDir) b = xDir;
      if (b > a) gfx_color((GfxRect){ a, yAxis - 0.5f, b - a, 1.0f }, 0.0f,
                         1.0f, 1.0f, 1.0f, 0.16f); }
    // Day marker over the first card of the day.
    if (newDay && x >= x0 - 8.0f) agDayLabel(f->agDay[c], x, top, 1.0f);
  }
  // STICKY day label: the first visible card's day started off-screen to the
  // left. Pinned at the content edge, and it gives way before the next day's.
  if (firstVis >= 0) {
    int c0 = firstVis, d0 = c0;
    while (d0 > 0 && !strcmp(f->agDay[d0 - 1], f->agDay[c0])) d0--;
    if (agCardX(r, d0, lw, step) < x0 - 8.0f) {
      char rot[64];
      int red = agLabelDay(f->agDay[c0], rot, sizeof rot);
      float lim = xDir, px = x0, a = 1.0f;
      int k;
      for (k = c0 + 1; k < f->n; k++)
        if (strcmp(f->agDay[k], f->agDay[c0])) { lim = agCardX(r, k, lw, step); break; }
      (void)red;
      { TxtLine med = txt_line(TXT_COND_CAPTION2, rot, 255, 255, 255, 255);
        float w = med.w + 2.2f * (float)strlen(rot) + 24.0f;
        if (px + w > lim) { a = anim_clamp((lim - x0) / w, 0.0f, 1.0f); px = lim - w; } }
      agDayLabel(f->agDay[c0], px, top, a);
    }
  }
}

static void drawShortcuts(int r, float y) {
  float w = widthRow(r), h = heightRow(r);
  static int last=-1;static Uint32 since;
  // Estado do ramo de GIF (#29), SEPARADO do da sequencia de JPEG desde o #141:
  // o GIF passou a poder sair da CAPA, e a troca de fonte no mesmo cartaz
  // tambem zera a pergunta ao arquivo. Ver gif_collection.h.
  static GcFocus gcFocus; static int gcStarted;
  if (!gcStarted) { gif_coll_focus_start(&gcFocus); gcStarted = 1; }
  // Quadro da sequencia de JPEG que ja esta resolvido, para nao reconsultar
  // o cache nos ~4 quadros de tela que cabem entre dois passos de 67 ms.
  static int seqIndex=-1;static GLuint seqTex;
  for (int c = 0; c < rows[r].n; c++) {
    float x = settings_content_x() + c * stepRow(r) - scrollX[r];
    if (x + w < 0 || x > NV_SCREEN_W) continue;
    float f = (*cardFocus(r,c)), radius = radiusOf(w, h);
    GfxRect card = {x, y, w, h};
    targetCard(x, y, w, h, r, c);
    // O ANEL E OPCIONAL (Ajustes > Foco no cartaz). Sem ele o foco continua
    // dito pelo tamanho e pela animacao do cartaz — o que sai e so a borda.
    if (f > .01f && settings_border_focus()) {
      float smaller = w < h ? w : h;
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      gfx_color((GfxRect){x - NV_RING_FOCUS, y - NV_RING_FOCUS,
        w + 2*NV_RING_FOCUS, h + 2*NV_RING_FOCUS},
        (radius * smaller + NV_RING_FOCUS) / (smaller + 2*NV_RING_FOCUS), ar, ag, ab, f);
    }
    gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G, NV_COLOR_SKELETON_B, 1);
    const ColFolder *folder=col_folder(rows[r].folders[c]);if(!folder)continue;
    const char *art_img = folder->cover;
    // POR CARTAZ, e nao estatico: diz se ESTE quadro esta desenhando o GIF, e a
    // resposta muda de cartaz para cartaz dentro do mesmo laco.
    int gifDrawing = 0;
    GLuint tex = art_img && art_img[0] ? tex_get_larg(art_img, w) : 0;
    // GIF DA CONTA, quando nao ha sequencia de JPEG (#29).
    //
    // O importador converte `focusGifUrl` em 001.jpg…090.jpg com ffmpeg, e o
    // ramo de baixo toca isso. Mas 117 das 169 pastas do pacote saem com
    // frames==0 — o importador so gera a sequencia quando o perfil trazia a URL
    // NA HORA da importacao —, e pasta que vem da conta nunca tem sequencia
    // nenhuma. Para todas essas, a unica animacao possivel e o proprio GIF.
    //
    // A FONTE (#141): focusGifUrl, ou a propria CAPA quando os bytes que
    // chegaram dela sao GIF e a conta nao mandou focusGifUrl. E, quando nao
    // anima, UMA linha por cartaz dizendo por que (gif_coll_register).
    //
    // So o Tizen anima: la gif.c decodifica o GIF num fio proprio e conta o
    // tempo. No webOS gif_can_animate e 0 e o cartaz fica na capa parada,
    // como hoje — e o arquivo nem e pedido; so o motivo vai ao log. Ver gif.h.
    if(focus.row==r&&focus.column==c&&folder->frames<1) {
      int id=rows[r].folders[c];Uint32 now=SDL_GetTicks();
      unsigned char magCover[4], mag[4];
      int hasMagCover=0, daCover=0, hasMag=0;
      GcReason reason=GC_ANIMATE;
      const char *source2;
      char key2[200];
      // A magica da capa so interessa sem focusGif: e uma busca no cache.
      if(!folder->focusGif[0]&&art_img&&art_img[0]) hasMagCover=tex_magic(art_img,magCover);
      source2=gif_coll_source(folder->focusGif,art_img,hasMagCover?magCover:NULL,&daCover);
      if(gif_coll_focus(&gcFocus,id,source2,now)) {
        // gif_stop SOLTA O FIO DE DECODE do cartaz anterior; e gif_texture
        // devolve 0 ate o primeiro quadro DESTE chegar (a textura e uma so, e
        // ainda tem o ultimo quadro do outro).
        gif_stop();
      }
      if(!source2) reason=gif_coll_no_source(art_img,hasMagCover?magCover:NULL);
      else if(NV_NO_GIF||settings_animations_reduced()) reason=GC_REDUCED;
      else if(!gif_can_animate()) reason=GC_DEVICE;
      else {
        // O ARQUIVO E PEDIDO FORA DO ATRASO de 350 ms. Dentro dele, o download so
        // comecaria depois do atraso e o primeiro quadro chegaria tarde; pedir
        // cedo custa uma consulta ao cache, que devolve NULL enquanto nao chegou.
        const char *fpath = tex_file(source2);
        if(!fpath) {
          // Sem arquivo: ou ainda nao chegou, ou chegou e nao e GIF (no Tizen
          // so GIF vira arquivo), ou era GIF e a poda levou (tex_file ja
          // pediu de novo, uma vez).
          hasMag=tex_magic(source2,mag);
          reason=!hasMag?GC_FILE_STILL:(gif_coll_eh_gif(mag)?GC_VANISHED:GC_FORMAT);
        } else {
          // gif_animated LE O ARQUIVO INTEIRO. Uma vez por cartaz, e nao por quadro.
          if(gcFocus.animate<0) {
            gcFocus.animate=gif_animated(fpath);
            gcFocus.reasonFile=gif_coll_reason_file(fpath,gcFocus.animate,gcFocus.magicFile);
          }
          if(gcFocus.animate<=0) { reason=gcFocus.reasonFile; memcpy(mag,gcFocus.magicFile,4); hasMag=1; }
          else if(now-gcFocus.since>350) {
            // A CADA DESENHO, sem passo de 67 ms (1.4.7): o relogio e de gif.c,
            // que so sobe as linhas que mudaram quando o quadro do GIF vence. O
            // passo de 67 ms prendia o GIF a 15 fps, abaixo do ritmo do arquivo.
            GLuint motion=gif_texture(fpath,480);
            if(motion){
              tex=motion;
              // A PROPORCAO DA CAPA NAO VALE AQUI. Abaixo o desenho usa
              // tex_aspect(arte), que e a da capa; o GIF do CDN pode vir em
              // qualquer proporcao. Zero deixa o desenho usar a moldura.
              gifDrawing=1;
            } else if(gif_refused(fpath)) reason=GC_BUDGET;
          }
        }
      }
      // OS PROVISORIOS ESPERAM O PRAZO: "ainda nao chegou" aos 200 ms e so um
      // download em andamento. Os definitivos saem na hora.
      if(reason!=GC_ANIMATE&&
         ((reason!=GC_FILE_STILL&&reason!=GC_COVER_STILL)||now-gcFocus.since>GIF_COLL_DEADLINE_MS)) {
        snprintf(key2,sizeof key2,"%s|%s",folder->groupId,folder->id);
        gif_coll_register(key2,folder->title,reason,source2?source2:art_img,source2?daCover:1,
                         hasMag?mag:NULL);
      }
    }
    if(focus.row==r&&focus.column==c&&folder->frames>0 && !NV_NO_GIF &&
       !settings_animations_reduced()) {
      int id=rows[r].folders[c];Uint32 now=SDL_GetTicks();
      if(last!=id){last=id;since=now;seqIndex=-1;seqTex=0;}
      if(now-since>350) {
        char frame[700];int index=(int)((now-since-350)/67)%folder->frames+1;
        // SO QUANDO O QUADRO DA SEQUENCIA MUDA, e nao a 60 por segundo.
        //
        // Este bloco pedia TRES texturas ao cache em TODO quadro — a atual e
        // duas de pre-busca — enquanto o indice so avanca a cada 67 ms. Numa
        // TV a 60 fps sao 180 consultas por segundo aos mesmos tres arquivos,
        // cada uma pegando o mutex que os dois fios de decode tambem disputam,
        // e cada uma remarcando `lastFrame` das tres entradas — o que
        // distorce o LRU a favor da sequencia e contra os cartazes visiveis.
        // O ramo do GIF logo acima ja andava no passo certo (`>=67`); este
        // ficou de fora.
        //
        // A textura resolvida fica guardada entre os passos, senao o cartaz
        // voltaria a capa parada nos quadros em que nao se consulta nada.
        if(index!=seqIndex){
          seqIndex=index;
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index);
          // PASSAGEIRA, e nao tex_get_larg: o quadro vale 67 ms, e pedido
          // como cartaz ele expulsava do cache, um por quadro, os posteres
          // das fileiras de cima (medido: 15 despejos/s com a tela parada).
          seqTex=tex_get_transient(frame,480);
          // UMA de pre-busca, nao duas: a segunda so existia para cobrir o
          // caso de a primeira nao ter chegado, e a 67 ms de passo ela chega.
          // Cada quadro da sequencia e 480x270 RGBA = 518 KB no cache; uma
          // pasta de 90 quadros sao 46 MB de um orcamento de 96.
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index%folder->frames+1);
          tex_get_transient(frame,480);
        }
        if(seqTex)tex=seqTex;
      }
    }
    if (tex) {
      gfx_tex_aspect_current = gifDrawing ? 0.0f : tex_aspect(art_img);
      // PASSA O FOCO, como a fileira de cartazes faz. Antes ia 0 fixo: o card
      // de COLECAO era o unico formato que nao clareava, nao ganhava o
      // especular e nao respondia ao foco de jeito nenhum — a queixa do dono
      // de que "tem cards que nao tem as animacoes de foco". A forma continua
      // diferente; a resposta ao foco, nao.
      gfx_rect(card, tex, GFX_CARD, f, 0, 0, radius, 0, 0, 0, 1);
      gfx_tex_aspect_current = 0;
      // E a profundidade tambem vale aqui, pelo mesmo interruptor dos cartazes.
      drawDepth(card, radius, settings_depth_posters());
    }
    // A propria capa e a identidade do catalogo. O nome/logo vinha sendo
    // desenhado novamente por cima dela e criava exatamente a duplicacao que
    // o usuario apontou em Netflix, Prime Video, Disney+ e nas listas IMDb.
    // Titulo de fileira continua no cabecalho; dentro do card fica somente a
    // arte, sem veu, badge ou logo auxiliar.
  }
}

static const char *heroTrailerYoutube(const char *imdb) {
#ifdef __EMSCRIPTEN__
  size_t j, size;
  if (!extras_hero_trailer_get(imdb, heroTrailerYoutubeId,
                                 sizeof heroTrailerYoutubeId)) return NULL;
  size = strlen(heroTrailerYoutubeId);
  if (size < 6 || size > 15) return NULL;
  for (j = 0; j < size; j++)
    if (!((heroTrailerYoutubeId[j] >= 'A' && heroTrailerYoutubeId[j] <= 'Z') ||
          (heroTrailerYoutubeId[j] >= 'a' && heroTrailerYoutubeId[j] <= 'z') ||
          (heroTrailerYoutubeId[j] >= '0' && heroTrailerYoutubeId[j] <= '9') ||
          heroTrailerYoutubeId[j] == '_' || heroTrailerYoutubeId[j] == '-')) return NULL;
  return heroTrailerYoutubeId;
#else
  (void)imdb;
#endif
  return NULL;
}

// O carrossel compartilha o mesmo contrato do pedido de trailer: espera
// enquanto a fonte ainda pode chegar, segura enquanto o elemento prepara e
// nunca segura quando a preferencia foi desligada. `home_update` chama esta
// funcao antes de home_trailer_step, entao o prazo tambem e o que libera a
// rotacao no quadro em que o trailer falhou.
static int heroTrailerHolding(Uint32 now) {
  const CatItem *ci;
  if (!settings_trailer_hero() || heroTrailerItem != heroCurrent) return 0;
  ci = cat_item_exact(heroCurrent);
  if (!ci || strcmp(heroTrailerImdb, ci->imdb) != 0) return 0;
  if (trailer_is_open()) {
    if (trailer_playing()) return 1;
    if (heroTrailerPreparingUntil &&
        (Sint32)(heroTrailerPreparingUntil - now) >= 0) return 1;
  }
  return !heroTrailerTried && heroTrailerSince &&
         now - heroTrailerSince <= NV_TRAILER_HERO_MAX_WAIT_MS;
}

// TRAILER IN THE EXPANDED POSTER (1.6, "Trailer no cartaz expandido"). Once
// the focused poster has opened to 16:9, its trailer plays muted inside it, on
// the same video plane as the hero: a rounded hole in the card and the art
// fading over it. Same sources and order as the hero (trailer_source.h). The
// card's rectangle comes from the last frame's drawing (posterRect); moving
// the focus, the poster closing or anything over the Home closes the video.
static int     posterItem = -1, posterRow = -1, posterCol = -1;
static char    posterImdb[64];
static Uint32  posterSince, posterPreparingUntil, posterRectEm;
static int     posterTried, posterAppleFailed, posterOpened;
static GfxRect posterRect, posterRectIsOpen;
// Since when the card's rectangle has stayed put (within 2 px). The trailer
// only opens on a card that has settled AND sits fully on screen: chasing a
// sliding card sent the video plane a new window every frame, and after many
// posters the app crashed (Roro, 06/12/2026). A plane rectangle past the
// screen edge is also something this TV does not accept (video.c).
static Uint32  posterStoppedSince;
static GfxRect posterRectWatched;
static float   posterFade;

static int posterOwner(void) { return posterOpened && trailer_is_open() && !trailer_full(); }
// LEAVING A PLAYING POSTER (Roro, 1.5.90: "it should go back to original size
// and move on to the next/previous card smoothly"). The video is not cut in
// the frame the focus moves: the closing card keeps its hole for a moment and
// the art fades in over the video while the card shrinks, then the trailer
// unloads. The plane itself never moves (one window per frame crashed the TV).
static int     posterLeaving, posterLeavesRow = -1, posterLeavesCol = -1;
static Uint32  posterLeavesEm;
#define POSTER_LEAVES_MAX_MS 320u
static void posterClose(int because, Uint32 now) {
  if (posterOwner()) {
    printf("[trailer] poster: reason %d, closes the trailer %s (+%u ms)\n", because,
           trailer_playing() ? "playing" : "not playing",
           posterSince ? (unsigned)(now - posterSince) : 0u);
    fflush(stdout);
    trailer_close();
  }
  posterOpened = 0; posterPreparingUntil = 0;
}
static void posterDisable(void) { if (posterItem >= 0) posterClose(5, SDL_GetTicks()); }   /* 5: YELLOW turned them off */

// POSTER TRAILER -> FULL SCREEN, without the title page (Roro, 07/12): CH+
// on a poster that plays its trailer. The video plane cannot be animated (a
// window per frame is what crashed the TV, see posterStoppedSince), so the
// motion is the card's ART: it grows from the card to the whole screen in GL,
// the plane is moved once underneath it, and the video fades in when it plays
// (with sound: the twin playlist reload happens while the art covers it).
// Back reverses it: the art covers the video, the plane goes back to the card
// muted, the art shrinks into the card and the poster trailer carries on.
enum { FULL_NOTHING = 0, FULL_GROWS, FULL_SCREEN, FULL_COVERS, FULL_SHRINKS };
#define FULL_GROWS_MS  440u
#define FULL_REVEAL_MS  300u
#define FULL_COVERS_MS   200u
#define FULL_WAIT_MS 8000u   // the twin never played: back to the card
static int     fullPhase;
static Uint32  fullT0;
static GfxRect fullOf;
static float   fullRadius;
static GLuint  posterTex;
static float   posterTexAsp, posterRadius;

static void fullArt(GfxRect r, float radius, float a) {
  if (!posterTex || a <= 0.001f) { gfx_color(r, radius, 0.05f, 0.05f, 0.055f, a); return; }
  gfx_card_force_cover_current = 1.0f;
  gfx_tex_aspect_current = posterTexAsp;
  gfx_rect(r, posterTex, GFX_CARD, 0.0f, 0.0f, 0.0f, radius, 0, 0, 0, a);
  gfx_tex_aspect_current = 0.0f;
  gfx_card_force_cover_current = 0.0f;
}
static GfxRect fullLerp(GfxRect a, GfxRect b, float e) {
  GfxRect r = { a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e,
                a.w + (b.w - a.w) * e, a.h + (b.h - a.h) * e };
  return r;
}
static int posterFullOpen(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  char u[1024];
  if (fullPhase || !posterOwner() || !trailer_image()) return 0;
  snprintf(u, sizeof u, "%s", trailer_source());
  if (!u[0]) return 0;
  fullOf = posterRectIsOpen; fullRadius = posterRadius;
  posterFade = 0.0f;           // no hole in the card from here: the art covers it
  trailer_open(u, screen, 1, 1);
  if (!trailer_is_open()) return 1;
  fullPhase = FULL_GROWS; fullT0 = now;
  printf("[trailer] poster: fullscreen\n"); fflush(stdout);
  return 1;
}
static void posterFullBack(Uint32 now) {
  if (fullPhase != FULL_SCREEN && fullPhase != FULL_GROWS) return;
  // Still growing: nothing was revealed, so no cover step. The plane goes back
  // to the card now and the art shrinks from where it is (the same curve run
  // backwards from the same point).
  if (fullPhase == FULL_GROWS) {
    Uint32 d = now - fullT0;
    if (d > FULL_GROWS_MS) d = FULL_GROWS_MS;
    if (trailer_is_open()) {
      char u[1024];
      snprintf(u, sizeof u, "%s", trailer_source());
      trailer_open(u, fullOf, 0, 0);
    }
    fullPhase = FULL_SHRINKS; fullT0 = now - (FULL_GROWS_MS - d);
    return;
  }
  fullPhase = FULL_COVERS; fullT0 = now;
}
// One step per frame, before the hero and the poster logic (which wait).
static int posterFullStep(int top, Uint32 now) {
  Uint32 d;
  if (!fullPhase) return 0;
  d = now - fullT0;
  if (!top) {                 // something took the screen: no animation owed
    if (trailer_is_open()) trailer_close();
    fullPhase = FULL_NOTHING; posterOpened = 0; posterFade = 0.0f;
    return 0;
  }
  switch (fullPhase) {
    case FULL_GROWS:
      if (d >= FULL_GROWS_MS && trailer_image()) { fullPhase = FULL_SCREEN; fullT0 = now; }
      else if (!trailer_is_open() || (d >= FULL_WAIT_MS && !trailer_swapping() && !trailer_image()))
        posterFullBack(now);
      break;
    case FULL_SCREEN:
      // It ended or failed: back into the card.
      if (!trailer_is_open() || !trailer_playing()) posterFullBack(now);
      break;
    case FULL_COVERS:
      if (d >= FULL_COVERS_MS) {
        // Covered: the plane goes back to the card, muted (twin reload), and
        // the art shrinks over it.
        if (trailer_is_open()) {
          char u[1024];
          snprintf(u, sizeof u, "%s", trailer_source());
          trailer_open(u, fullOf, 0, 0);
        }
        fullPhase = FULL_SHRINKS; fullT0 = now;
      }
      break;
    case FULL_SHRINKS:
      if (d >= FULL_GROWS_MS) {
        fullPhase = FULL_NOTHING; posterFade = 0.0f;
        // The card's own logic takes over: the video fades in when it plays.
        posterRectIsOpen = fullOf;
        posterPreparingUntil = now + NV_TRAILER_HERO_PREPARES_MS;
      }
      break;
  }
  return fullPhase != FULL_NOTHING;
}
static int posterFullEvent(const SDL_Event *e) {
  // POSTER TRAILER IN FULL SCREEN eats the keyboard: Back shrinks it into the
  // card, UP/DOWN sound, OK pause (trailer_event); while it animates, nothing.
  if (fullPhase) {
    if (e->type == SDL_KEYDOWN && fullPhase == FULL_SCREEN) {
      SDL_Keycode kv = e->key.keysym.sym;
      if (kv == SDLK_AC_BACK || kv == SDLK_ESCAPE || kv == SDLK_BACKSPACE ||
          kv == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK)
        posterFullBack(SDL_GetTicks());
      else trailer_event(e);
    } else if (e->type == SDL_KEYDOWN && fullPhase == FULL_GROWS &&
               (e->key.keysym.sym == SDLK_AC_BACK || e->key.keysym.scancode == NV_SCANCODE_BACK))
      posterFullBack(SDL_GetTicks());
    return 1;
  }
  // On the playing poster CH+ grows the trailer to full screen with sound and
  // CH- (or GREEN) turns the sound on and off where it is.
  if (posterOwner() && e->type == SDL_KEYDOWN) {
    int sc = e->key.keysym.scancode;
    SDL_Keycode kc = e->key.keysym.sym;
    if (sc == NV_SCANCODE_CH_UP || kc == SDLK_PAGEUP) {
      if (!e->key.repeat) posterFullOpen(SDL_GetTicks());
      return 1;
    }
    if (sc == NV_SCANCODE_CH_DOWN || kc == SDLK_PAGEDOWN) {
      if (!e->key.repeat && trailer_sound_available()) trailer_set_sound(!trailer_sound());
      return 1;
    }
  }
  return 0;
}
int home_trailer_full(void) { return fullPhase != FULL_NOTHING; }
// Drawn over everything the Home shows, the top bar included (app.c).
// The RED key's answer: a small pill, top right, that fades in and out.
void home_draw_message(Uint32 now) {
  Uint32 d;
  float a;
  TxtLine l;
  GfxRect r;
  if (!messagePosterEm) return;
  d = now - messagePosterEm;
  if (d >= 1700u) { messagePosterEm = 0; return; }
  a = d < 160u ? anim_smooth(d / 160.0f) : d > 1300u ? 1.0f - anim_smooth((d - 1300u) / 400.0f) : 1.0f;
  l = txt_line(TXT_CAPTION2, settings_trailer_poster()
                ? i18n("Poster trailers: on")
                : i18n("Poster trailers: off"), 245, 245, 245, 255);
  r = (GfxRect){ NV_SCREEN_W - 96 - l.w - 56, 120, l.w + 56, l.h + 24 };
  gfx_color(r, NV_RADIUS_PILL, 0.06f, 0.06f, 0.07f, 0.78f * a);
  txt_draw_alpha(l, r.x + 28, r.y + 12, a);
}

void home_draw_about(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float p, e;
  Uint32 d;
  if (!fullPhase) return;
  d = now - fullT0;
  switch (fullPhase) {
    case FULL_GROWS:
      p = (float)d / (float)FULL_GROWS_MS; if (p > 1.0f) p = 1.0f;
      e = settings_animations_reduced() ? 1.0f : anim_smooth(p);
      gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, e);
      fullArt(fullLerp(fullOf, screen, e), fullRadius * (1.0f - e), 1.0f);
      break;
    case FULL_SCREEN:
      p = (float)d / (float)FULL_REVEAL_MS; if (p > 1.0f) p = 1.0f;
      gfx_hole(screen);
      // The sound swap after a full-screen UP/DOWN: art, not black.
      if (trailer_swapping()) p = 0.0f;
      if (p < 1.0f) fullArt(screen, 0.0f, 1.0f - anim_smooth(p));
      trailer_draw_help(p);
      break;
    case FULL_COVERS:
      p = (float)d / (float)FULL_COVERS_MS; if (p > 1.0f) p = 1.0f;
      gfx_hole(screen);
      fullArt(screen, 0.0f, anim_smooth(p));
      break;
    case FULL_SHRINKS:
      p = (float)d / (float)FULL_GROWS_MS; if (p > 1.0f) p = 1.0f;
      e = settings_animations_reduced() ? 1.0f : anim_smooth(p);
      gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f - e);
      fullArt(fullLerp(screen, fullOf, e), fullRadius * e, 1.0f);
      break;
  }
}

static void posterTrailerStep(int top, float dt, Uint32 now) {
  const CatItem *ci = NULL;
  int ready = top && !focusHero && settings_trailer_poster() &&
               expRow == focus.row && expColumn == focus.column &&
               (canExpand(focus.row) ? expOpens >= 0.98f
                                           : trailerNoExpand(focus.row) && expWaited) &&
               posterRectEm && now - posterRectEm < 250u &&
               posterRect.x >= 0.0f && posterRect.y >= 0.0f &&
               posterRect.x + posterRect.w <= NV_SCREEN_W && posterRect.y + posterRect.h <= NV_SCREEN_H;
  if (fabsf(posterRect.x - posterRectWatched.x) > 2.0f || fabsf(posterRect.y - posterRectWatched.y) > 2.0f ||
      fabsf(posterRect.w - posterRectWatched.w) > 2.0f || fabsf(posterRect.h - posterRectWatched.h) > 2.0f) {
    posterRectWatched = posterRect;
    posterStoppedSince = now;
  }
  if (ready) {
    ci = cat_item_exact(rowItemIndex(&rows[expRow], expColumn));
    if (!ci || (strncmp(ci->imdb, "tt", 2) && strncmp(ci->imdb, "tmdb:", 5))) ready = 0;
  }
  // The fade-out of a poster we left: close once the art covers the video.
  if (posterLeaving) {
    posterFade = anim_spring(posterFade, 0.0f, dt, NV_SPRING_FOCUS);
    if (!top || !trailer_is_open() || posterFade < 0.03f || now - posterLeavesEm > POSTER_LEAVES_MAX_MS) {
      if (trailer_is_open() && !trailer_full()) {
        printf("[trailer] poster: left, closes the trailer after the fade (+%u ms)\n",
               (unsigned)(now - posterLeavesEm));
        fflush(stdout);
        trailer_close();
      }
      posterLeaving = 0; posterLeavesRow = posterLeavesCol = -1; posterFade = 0.0f;
    }
  }
  // Focus left a poster whose video shows: fade instead of cutting.
  if (top && !posterLeaving && posterOwner() && trailer_image() && posterFade > 0.05f &&
      !settings_animations_reduced() &&
      (!ready || posterRow != expRow || posterCol != expColumn)) {
    posterLeaving = 1; posterLeavesEm = now;
    posterLeavesRow = posterRow; posterLeavesCol = posterCol;
    posterOpened = 0; posterPreparingUntil = 0;
    posterItem = posterRow = posterCol = -1; posterImdb[0] = 0;
    posterSince = 0; posterTried = posterAppleFailed = 0;
    if (!ready) return;
  }
  if (!ready) {
    if (posterItem >= 0) posterClose(1, now);   /* 1: left the scene */
    posterItem = posterRow = posterCol = -1; posterImdb[0] = 0;
    posterSince = 0; posterTried = posterAppleFailed = 0;
    if (!posterLeaving) posterFade = 0.0f;
    return;
  }
  if (posterRow != expRow || posterCol != expColumn || strcmp(posterImdb, ci->imdb)) {
    if (posterItem >= 0) posterClose(2, now);   /* 2: another poster */
    posterItem = rowItemIndex(&rows[expRow], expColumn);
    posterRow = expRow; posterCol = expColumn;
    snprintf(posterImdb, sizeof posterImdb, "%s", ci->imdb);
    posterSince = now; posterTried = posterAppleFailed = 0;
    if (!posterLeaving) posterFade = 0.0f;
    trailer_apple_request(ci->imdb, ci->title_text, ci->meta, ci->kind[0] ? !strcmp(ci->kind, "series") : 0);
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) trailer_imdb_request_kind(ci->imdb, ci->kind[0] ? !strcmp(ci->kind, "series") : -1);
  }
  // Someone else (the hero, the title page) took the video plane.
  if (posterOpened && !trailer_is_open()) {
    // An Apple error gets one more try with the next source, like the hero.
    if (trailer_failed() && !posterAppleFailed && posterTried == 1) {
      posterAppleFailed = 1; posterTried = 0;
    }
    posterOpened = 0; posterPreparingUntil = 0;
  }
  if (posterOwner()) {
    if (trailer_playing()) posterPreparingUntil = 0;
    else if (posterPreparingUntil && (Sint32)(now - posterPreparingUntil) >= 0) {
      posterClose(3, now);   /* 3: no playing in time */
      if (posterTried == 1 && !posterAppleFailed) { posterAppleFailed = 1; posterTried = 0; }
    }
    // The card moved after the video opened (row scrolled): close rather
    // than chase it frame by frame; it reopens once the card settles again.
    if (posterOwner() &&
        (fabsf(posterRect.x - posterRectIsOpen.x) > 6.0f || fabsf(posterRect.y - posterRectIsOpen.y) > 6.0f ||
         fabsf(posterRect.w - posterRectIsOpen.w) > 6.0f || fabsf(posterRect.h - posterRectIsOpen.h) > 6.0f)) {
      posterClose(4, now);   /* 4: the card moved */
      posterTried = 0;
    }
  }
  if (!trailer_is_open() && !posterTried && !screensaver_active() &&
      now - posterSince >= NV_TRAILER_POSTER_WAIT_MS &&
      posterStoppedSince && now - posterStoppedSince >= 300u) {
    TrailerCandidates c;
    TrailerDecision d;
    const char *u = NULL;
    int which = 0, won = now - posterSince >= NV_TRAILER_HERO_MAX_WAIT_MS;
    memset(&c, 0, sizeof c);
    c.apple = trailer_apple_url(ci->imdb);
    c.appleAnswered = trailer_apple_answered(ci->imdb) || won;
    c.appleFailed = posterAppleFailed;
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) {
      c.imdb = trailer_imdb_url(ci->imdb, NULL);
      c.imdbAnswered = trailer_imdb_answered(ci->imdb) || won;
    } else c.imdbAnswered = 1;
    c.youtube = NULL;          // never an embed inside a poster
    c.youtubeAnswered = 1;
    d = trailer_source_choose(trailer_source_setting(), trailer_source_tizen(), &c, &u, &which);
    if (d == TRF_OPENS && u) {
      posterTried = which == TRF_APPLE ? 1 : 2;
      posterPreparingUntil = now + NV_TRAILER_HERO_PREPARES_MS;
      posterRectIsOpen = posterRect;
      trailer_open(u, posterRect, 0, 0);
      posterOpened = trailer_is_open();
      if (!posterOpened) { posterPreparingUntil = 0; if (posterTried == 1) { posterAppleFailed = 1; posterTried = 0; } }
    } else if (d != TRF_WAIT || won) {
      printf("[trailer] poster: no source for %s, art stays\n", ci->imdb);
      fflush(stdout);
      posterTried = 3;
    }
  }
  if (posterLeaving) return;   // the fade above owns posterFade
  { // A card that isn't 16:9 (4:3 editorial) waits for the cropped window:
    // before it the plane shows the whole frame squeezed into the card.
    float asp = posterRectIsOpen.h > 1.0f ? posterRectIsOpen.w / posterRectIsOpen.h : 0.0f;
    int shape = asp > 1.74f && asp < 1.82f;
    float target = (posterOwner() && trailer_image() && (shape || trailer_cropped())) ? 1.0f : 0.0f;
    // Sound swap: the video plane is empty for a moment. The art comes back at
    // once, not through a fade that would show the black under it.
    if (posterOwner() && trailer_swapping()) posterFade = 0.0f;
    posterFade = settings_animations_reduced() ? target : anim_spring(posterFade, target, dt, NV_SPRING_SCROLL); }
}

void home_trailer_step(int top, float dt, Uint32 now) {
  const CatItem *ci = NULL;
  int ready;
  Uint32 elapsed;
  if (posterFullStep(top, now)) return;   // poster trailer in full screen
  if (!trailer_supported()) return;
  ready = top && focusHero && settings_hero_on() && settings_trailer_hero() &&
           !screensaver_active() &&
           heroWanted < 0 && heroCurrent >= 0 && heroEnters >= 0.999f && heroLeaves <= 0.001f &&
           !(focus.row >= 0 && focus.row < nRows &&
             (rows[focus.row].kind == ROW_CATALOGS ||
              rows[focus.row].kind == ROW_SOCIAL));
  if (ready) ci = cat_item_exact(heroCurrent);
  if (!ready || !ci || !ci->imdb[0]) {
    // Hero deixou de estar pronto (foco saiu, transicao da arte, detalhe por
    // cima): fecha. E o outro caminho de fechamento que o prazo nao ve —
    // o emulador mostrou "estado -1 -> -2 +8613ms" sem mais nada.
    if (heroTrailerItem >= 0 && trailer_is_open() && !trailer_full()) {
      printf("[trailer] hero: left the scene, closes the trailer %s (state %d, +%u ms)\n",
             trailer_playing() ? "playing" : "not playing", trailer_state(),
             heroTrailerSince ? (unsigned)(now - heroTrailerSince) : 0u);
      fflush(stdout);
      trailer_close();
    }
    heroTrailerItem = -1; heroTrailerSince = 0; heroTrailerTried = 0;
    heroTrailerImdb[0] = 0;
    heroTrailerPreparingUntil = 0; heroTrailerSource = 0; heroTrailerAppleFailed = 0;
    heroTrailerFade = 0.0f;
  } else if (heroTrailerItem != heroCurrent || strcmp(heroTrailerImdb, ci->imdb) != 0) {
    // A rotacao do carrossel roda ANTES deste passo (home_update): quando
    // o prazo de preparo vence, heroTrailerHolding solta e o hero troca de
    // titulo no mesmo quadro — o fechamento acontece AQUI, nao no ramo do
    // prazo abaixo. Sem esta linha o registro so mostrava o elemento sumir
    // (emulador, 22/09/2026: "estado -1 -> -2 +5157ms" e nada mais).
    if (trailer_is_open() && !trailer_full()) {
      printf("[trailer] hero: title change closes the trailer %s (state %d, +%u ms)\n",
             trailer_playing() ? "playing" : "not playing", trailer_state(),
             heroTrailerSince ? (unsigned)(now - heroTrailerSince) : 0u);
      fflush(stdout);
      trailer_close();
    }
    heroTrailerItem = heroCurrent; heroTrailerSince = now; heroTrailerTried = 0;
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb);
    heroTrailerPreparingUntil = 0; heroTrailerSource = 0; heroTrailerAppleFailed = 0;
    heroTrailerFade = 0.0f;
    trailer_apple_request(ci->imdb, ci->title_text, ci->meta, ci->kind[0] ? !strcmp(ci->kind, "series") : 0);
#ifdef __EMSCRIPTEN__
    // A consulta do hero e so /videos; extras_request (ficha, creditos,
    // relacionados e imagens) continua reservado para a pagina de detalhe.
    extras_hero_trailer_request(ci->imdb,
                              ci->kind[0] ? !strcmp(ci->kind, "series") : 0,
                              ci->tmdb);
#endif
    // O IMDb exige Referer, que navegador nenhum deixa por (e o CORS dele so
    // aceita imdb.com): na Samsung so pelo servico de recomendacoes (#136).
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) trailer_imdb_request_kind(ci->imdb, ci->kind[0] ? !strcmp(ci->kind, "series") : -1);
  } else {
    elapsed = now - heroTrailerSince;
#ifdef __EMSCRIPTEN__
    // O worker tem uma janela de retry própria. Chamar aqui é barato e
    // idempotente enquanto a mesma fonte ainda pode chegar; depois de uma
    // falha transitória, o cooldown deixa a mesma obra tentar de novo sem
    // depender de uma troca de destaque.
    if (!heroTrailerTried)
      extras_hero_trailer_request(ci->imdb,
                                ci->kind[0] ? !strcmp(ci->kind, "series") : 0,
                                ci->tmdb);
#endif
    // Um elemento que ficou em buffering nao pode congelar a home. Fechar
    // aqui tambem invalida a fonte antiga antes de a proxima arte entrar.
    if (trailer_is_open() && !trailer_playing() && heroTrailerPreparingUntil &&
        (Sint32)(now - heroTrailerPreparingUntil) >= 0) {
      printf("[trailer] hero: not playing after %d ms (%s, state %d), %s\n",
             NV_TRAILER_HERO_PREPARES_MS, trailer_source_name(heroTrailerWhich),
             trailer_state(),
             heroTrailerSource == 1 && trailer_source_after(trailer_source_setting(), trailer_source_tizen(), TRF_APPLE)
               ? "tries the next source" : "gives up");
      fflush(stdout);
      trailer_close();
      heroTrailerPreparingUntil = 0;
      heroTrailerFade = 0.0f;
      if (heroTrailerSource == 1) {
        heroTrailerAppleFailed = 1;
        heroTrailerTried = 0; // a proxima tentativa pode ser YouTube
      } else {
        heroTrailerTried = 1;
        heroTrailerSource = 3;
      }
    }
  }
  // trailer_update fecha o elemento que recebeu erro depois deste passo;
  // consumir a marca no quadro seguinte transforma somente erro de Apple em
  // fallback. Um fechamento normal (ended/Voltar) nunca cai no YouTube.
  if (heroTrailerSource == 1 && !trailer_is_open() && trailer_failed() && !heroTrailerAppleFailed) {
    printf("[trailer] hero: apple gave an error, %s\n",
           trailer_source_after(trailer_source_setting(), trailer_source_tizen(), TRF_APPLE)
             ? "tries the next source" : "fixed source, art stays");
    fflush(stdout);
    heroTrailerAppleFailed = 1;
    heroTrailerTried = 0;
    heroTrailerPreparingUntil = 0;
    heroTrailerFade = 0.0f;
  }
  elapsed = now - heroTrailerSince;
  if (ready && ci && ci->imdb[0] && heroTrailerItem == heroCurrent &&
      !trailer_is_open() && !heroTrailerTried &&
      now - heroTrailerSince >= NV_TRAILER_HERO_WAIT_MS) {
    // A ORDEM e a do ajuste "Fonte do trailer" (trailer_source.h). Automatico:
    // Apple (HLS matted) antes do IMDb (MP4 com tarja, LG) ou do YouTube (id
    // da busca enxuta do TMDB, Samsung); uma fonte fixa e a unica tentada.
    //
    // A APPLE TEM A JANELA INTEIRA (ate NV_TRAILER_HERO_MAX_WAIT_MS) antes
    // da seguinte, tambem na Samsung. Antes, com um id do YouTube em maos, o
    // hero o abria ja aos 1,2 s se a Apple ainda nao tinha respondido — e a
    // resposta da Apple agora inclui baixar o master para escolher a variante
    // (trailer_apple.c, variantMedia), ~0,3 s a mais. No emulador isso deu
    // YouTube aos 90,1 s e a Apple pronta aos 90,4 s; o embed do YouTube nao
    // produziu `playing` em 3,5 s (na TV ele cai em "Video player
    // configuration error", #82/#86), e o trailer bom ficou de fora.
    // Vencida a janela, quem nao respondeu conta como "sem trailer" e a fila
    // anda (trailer_source_choose cede a vez a quem respondeu vazio).
    TrailerCandidates c;
    TrailerDecision d;
    const char *u = NULL;
    int which = 0, won = elapsed >= NV_TRAILER_HERO_MAX_WAIT_MS;
    memset(&c, 0, sizeof c);
    c.apple = trailer_apple_url(ci->imdb);
    c.appleAnswered = trailer_apple_answered(ci->imdb) || won;
    c.appleFailed = heroTrailerAppleFailed;
    if ((!trailer_source_tizen() || trailer_source_imdb_tizen()) && trailer_source_imdb_mute()) {
      c.imdb = trailer_imdb_url(ci->imdb, NULL);
      c.imdbAnswered = trailer_imdb_answered(ci->imdb) || won;
    } else c.imdbAnswered = 1;
#ifdef __EMSCRIPTEN__
    // SEM YOUTUBE NO DESTAQUE DA SAMSUNG (#136). O iframe do embed custa
    // segundos de fio principal nesta TV — registro da AU7000: raf-max=1034
    // ms, longtask-max=934 ms atribuido ao iframe, FPS=6.7 — e depois cai no
    // erro 153 ("Video player configuration error") e o hero fecha sem
    // `playing` aos 6,5 s. O destaque troca a cada seta: e o pior lugar para
    // ele. Aqui so <video> (Apple, IMDb); o YouTube fica na pagina do titulo.
    // A lista do TMDB ainda e pedida (heroTrailerYoutube), mas nao abre.
    (void)heroTrailerYoutube;
    c.youtube = NULL;
    c.youtubeAnswered = 1;
#else
    c.youtubeAnswered = won;
#endif
    d = trailer_source_choose(trailer_source_setting(), trailer_source_tizen(), &c, &u, &which);
    if (d == TRF_WAIT && !won) goto trailer_hero_end;
    if (d == TRF_OPENS && u) {
      // 1 = Apple (erro dela libera UMA tentativa da proxima fonte), 2 = a
      // ultima da fila (YouTube ou IMDb: erro/prazo dela e o fim). O IMDb da LG
      // contava como 1, e o erro dele reabria o proprio IMDb em laco.
      int last = which != TRF_APPLE;
      heroTrailerTried = 1;
      heroTrailerSource = last ? 2 : 1;
      heroTrailerWhich = which;
      heroTrailerPreparingUntil = heroTrailerDeadlinePrep(now);
      trailer_open(u, heroArtRect, 0, 0);
      // trailer_open e void por compatibilidade com o player nativo; no
      // browser ainda pode recusar a criacao (canvas ausente). Tratar isso
      // como erro da fonte evita deixar a tentativa marcada para sempre.
      if (!trailer_is_open()) {
        heroTrailerPreparingUntil = 0;
        if (last) {
          heroTrailerTried = 1;
          heroTrailerSource = 3;
        } else {
          heroTrailerAppleFailed = 1;
          heroTrailerTried = 0;
          heroTrailerFade = 0.0f;
        }
      }
    } else {
      // Sem fonte depois do orçamento, deixa a arte e o carrossel seguirem.
      printf("[trailer] hero: no source in %u ms (setting %d, apple %s), art stays\n", elapsed,
             trailer_source_setting(),
             heroTrailerAppleFailed ? "failed" : trailer_apple_answered(ci->imdb) ? "no trailer" : "no reply");
      fflush(stdout);
      heroTrailerTried = 1;
      heroTrailerSource = 3;
      heroTrailerFade = 0.0f;
    }
  }
trailer_hero_end:
  { float target = (heroTrailerItem >= 0 && heroTrailerItem == heroCurrent &&
                  trailer_is_open() && !trailer_full() && trailer_image()) ? 1.0f : 0.0f;
    if (trailer_swapping()) heroTrailerFade = 0.0f;   // sound swap: art, not black
    heroTrailerFade = anim_spring(heroTrailerFade, target, dt, NV_SPRING_SCROLL); }
  posterTrailerStep(top, dt, now);
}

void home_draw(Uint32 now) {
  // O REBORDO DO CARTAZ EM FOCO e ajuste da pessoa, e ele mora no shader do
  // GFX_CARD (nao e um retangulo desenhado por cima): por isso vai por uma
  // variavel de modulo, uma vez por quadro, e nao em cada chamada.
  gfx_border_focus_current = settings_border_focus() ? 1.0f : 0.0f;
  drawBg();
  float pd = detail_progress();
  if (settings_hero_on()) drawHero(now, pd);
  if (settings_hero_on())
    pointer_target(0, 0, NV_SCREEN_W, NV_SHELF_TOP - 96, pointerHero, NULL, 0, 0);

  // ABERTURA DO DETALHE: as fileiras DESCEM e apagam; a arte de fundo fica.
  //
  // E o movimento que o dono descreveu — "so os posters descem e mantem o
  // background". O detalhe ja nao voa mais a partir do card: a arte dele entra
  // em tela cheia ganhando opacidade, entao o que o olho segue e a saida das
  // fileiras. Descer 8% da altura da tela e o bastante para ler como saida sem
  // que a ultima fileira suma antes da hora.
  //
  // O `pd` vem da MESMA mola que o detalhe usa para desenhar (detail_progress),
  // e nao de um relogio proprio: dois relogios descasariam e a home sairia
  // adiantada ou atrasada em relacao a arte que entra.
  float descent = pd * NV_SCREEN_H * 0.08f;
  if (pd >= 0.996f) return;   // detalhe assentado: nada da home aparece

  // VIEWPORT DAS FILEIRAS. `.home-modern-rows-viewport` (components.css:6929) e
  // um bloco absoluto com bottom:0, height 52% e overflow-y:auto — ou seja as
  // fileiras rolam DENTRO dos 52% de baixo e o que sobe alem disso e CLIPADO.
  // O port desenhava as fileiras soltas sobre a tela inteira, e por isso a
  // fileira que saia por cima aparecia atravessada no bloco do hero em vez de
  // sumir. O hero nao rola: so o conteudo dele muda com o foco.
  if (nRows > 0 && homeHolding(now)) {
    // Three dots breathing in turn, and the word: the rows are coming.
    float x = settings_content_x(), yy = NV_SHELF_TOP - scrollY + 10.0f + descent;
    if (settings_style16()) {
      // 1.6: the SHAPE of the rows that are coming, shimmering, not a word.
      left_row(x, yy, NV_CARD_W, NV_CARD_H, 24.0f, 9, 14.0f, 0.9f);
      left_row(x, yy + NV_CARD_H + 110.0f, NV_CARD_W, NV_CARD_H, 24.0f, 9, 14.0f, 0.6f);
    } else {
    TxtLine t = txt_line(TXT_COND_HERO_META, i18n("Loading"), 200, 203, 210, 255);
    txt_draw_alpha(t, x, yy, 0.85f);
    for (int k = 0; k < 3; k++) {
      float phase = (float)((now / 6u + (Uint32)k * 60u) % 300u) / 300.0f;
      float a = 0.25f + 0.75f * (0.5f + 0.5f * sinf(phase * 6.2832f));
      gfx_color((GfxRect){ x + t.w + 14.0f + k * 16.0f, yy + t.h * 0.5f - 4.0f, 8.0f, 8.0f },
              0.5f, 1.0f, 1.0f, 1.0f, a);
    }
    }
    gfx_opacity_group = 1;
    gfx_border_focus_current = 1.0f;
    return;
  }
  gfx_crop(0, NV_SHELF_TOP-96, NV_SCREEN_W, NV_SCREEN_H - NV_SHELF_TOP+96);
  float y = NV_SHELF_TOP - scrollY + descent;
  // NENHUMA FILEIRA. Nao e o arranque (ali a home mostra o catalogo do pacote
  // ou o do cache): e o caso de a pessoa ter desligado todas em Ajustes. Sem
  // texto, o hero sozinho com o resto da tela vazia le como travamento — e ela
  // nao teria como adivinhar que foi ela quem apagou a home.
  if (nRows < 1) {
    float tx = settings_content_x();
    TxtLine t = txt_line(TXT_COND_ROW_TITLE, "No active rows", 240, 241, 245, 255);
    txt_draw(t, tx, NV_SHELF_TOP);
    txt_block(TXT_COND_CAPTION,
              "Enable rows in Settings, under Home rows.",
              183, 186, 194, tx, NV_SHELF_TOP + t.h + 14.0f,
              NV_SCREEN_W - tx - NV_HOME_SAFE_RIGHT, 34, 1, 2);
  }
  // ENTRADA EM CASCATA. Reentra quando as fileiras ficaram fora da tela por
  // um tempo — MAS NAO na volta do detalhe: ali elas ja sobem de volta pela
  // mola do proprio detalhe (`descida`), e duas animacoes no mesmo gesto
  // descasariam.
  int reenters = (!rowsViewsEm || now - rowsViewsEm > 1500u) && pd <= 0.001f;
  int orderRow = 0;
  rowsViewsEm = now ? now : 1u;
  // A LUZ DO FOCO: uma varredura por foco novo, nenhuma com a tecla presa.
  float sweepFocus = reveal_sweep(&revSweep,
                                 focusHero ? -1 : focus.row * (CAT_MAX+1) + focus.column, now);
  for (int r = 0; r < nRows; r++) {
    KindRow kind = rows[r].kind;
    float fade=anim_clamp((y-(NV_SHELF_TOP-80))/80,0,1);
    gfx_opacity_group=fade*fade*(3-2*fade);
    const float groupRow = gfx_opacity_group;
    { int n = rows[r].n;
      int visible = y < NV_SCREEN_H && y + headRow(r) + heightRow(r) > NV_SHELF_TOP - 96;
      // Fileira que acabou de ganhar itens (o catalogo chegou) ou a volta
      // depois de uma ausencia. So as VISIVEIS: as de baixo ja estarao
      // assentadas quando o foco descer ate elas.
      if (n > 0 && visible && (reenters || rowNBefore[r] == 0))
        rowEntersEm[r] = now + (Uint32)(orderRow * NV_ENTERS_ROW_MS);
      else if (!visible)
        rowEntersEm[r] = 0;
      if (visible && n > 0) orderRow++;
      rowNBefore[r] = n;
      // Assentou de vez: zera para o card perguntar de graca.
      if (rowEntersEm[r] && (Sint32)(now - rowEntersEm[r]) >
          (Sint32)(NV_ENTERS_MS + NV_ENTERS_STEP_MS * NV_ENTERS_MAX_COL + 40))
        rowEntersEm[r] = 0;
      gfx_opacity_group = groupRow * reveal_enters(rowEntersEm[r], 0.0f, now); }
    float lw = widthRow(r);
    float lh = heightRow(r), step = stepRow(r);
    float artH = lh;
    // `y` é o topo do cabeçalho da fileira; os cards começam depois do título.
    // Separar os dois evita que o título da fileira seguinte seja desenhado
    // sobre a arte da anterior quando a fileira tem cards altos.
    float cardY = y + headRow(r);

    int landscape = editorial(kind) || ((kind != ROW_CONTINUE) && settings_posters_landscape());
    int labelOutside = hasLabel(kind);
    if (y < NV_SCREEN_H + 200 && y + headRow(r) + lh > -200) {
      // `catalogTypeSuffixEnabled`. formatCatalogRowTitle (homeUtils.js:62) faz
      // `if (!showTypeSuffix) return base;` — devolve o nome capitalizado e
      // pronto. Aqui o sufixo e tirado no DESENHO e nao na descoberta, senao a
      // preferencia so valeria depois que a rede trouxesse os catalogos de
      // novo — ou seja, so no proximo arranque.
      const char *rotRow = rows[r].title_text;
      char noSuffix[96];
      if (!settings_suffix_kind() && rotRow) {
        const char *cut = strstr(rotRow, " - ");
        const char *last = NULL;
        while (cut) { last = cut; cut = strstr(cut + 3, " - "); }
        if (last && (!strcmp(last + 3, "Filme") || !strcmp(last + 3, "S\xc3\xa9rie")
                       || !strcmp(last + 3, i18n("Filme")) || !strcmp(last + 3, i18n("S\xc3\xa9rie")))) {
          size_t n = (size_t)(last - rotRow);
          if (n >= sizeof noSuffix) n = sizeof noSuffix - 1;
          memcpy(noSuffix, rotRow, n);
          noSuffix[n] = 0;
          rotRow = noSuffix;
        }
      }
      TxtLine tl = txt_line_cut(TXT_COND_ROW_TITLE, rotRow, 245, 246, 249, 255,
                                    NV_SCREEN_W - settings_content_x() - 180);
      txt_draw(tl, settings_content_x(), y);
      if(kind==ROW_SOCIAL) {
        const char *brand=extras_path_brand_name("trakt_wordmark");
        GLuint logo=tex_get(brand);float ap=logo?tex_aspect(brand):2.66f;
        if(ap<=0)ap=2.66f;
        if(logo)gfx_rect((GfxRect){settings_content_x()+tl.w+18,y+(tl.h-30)*.5f,30*ap,30},
                         logo,GFX_BRAND,0,0,0,0,.95f,.93f,.94f,1);
      }
      if(!strncmp(rows[r].catId,"ai_",3)) {
        TxtLine ai=txt_line(TXT_COND_HERO_META,"AI-powered",183,192,219,255);
        txt_draw(ai,settings_content_x()+tl.w+22,y+(tl.h-ai.h)*.5f);
      }
      if (focus.row == r && !focusHero) {
        char pos[32];
        if (focus.column < rows[r].n)
          snprintf(pos, sizeof pos, "%d / %d", focus.column + 1,
                   rows[r].listContinues ? rows[r].total : rows[r].n);
        else snprintf(pos, sizeof pos, "See all");
        // PILULA ESCURA ATRAS DO CONTADOR. A fileira de baixo corre sobre a arte
        // do destaque, e cinza 186 direto sobre um fundo claro sumia — o "See
        // all" do fim da fileira virou um "all" solto na C9 (22/09, arte clara
        // de One Night Only). O veu so escurece a esquerda, onde mora o titulo;
        // a direita a arte chega quase crua.
        char posTr[32];
        snprintf(posTr, sizeof posTr, "%s", focus.column < rows[r].n ? pos : i18n(pos));
        TxtLine lp = txt_line(TXT_COND_HERO_META, posTr, 238, 240, 245, 255);
        float px = NV_SCREEN_W - NV_HOME_SAFE_RIGHT - lp.w, py = y + (tl.h - lp.h)*.5f;
        gfx_color((GfxRect){ px - 16.0f, py - 6.0f, lp.w + 32.0f, lp.h + 12.0f }, 0.5f,
                0.04f, 0.045f, 0.055f, 0.62f);
        txt_draw(lp, px, py);
      }
      if (kind == ROW_CATALOGS) {
        drawShortcuts(r, cardY);
        y += headRow(r) + heightTotalRow(r) + rowGap();
        continue;
      }

      // CARD "VER TUDO" no fim da fileira. Desenhado antes do laco dos cartazes
      // para nao herdar as variaveis dele; ele nao e um titulo e nao usa arte.
      //
      // MEDIDO no web (.home-seeall-card-inner): moldura de 2 px em
      // rgba(255,255,255,0.12) sobre rgba(255,255,255,0.06), seta e rotulo
      // empilhados e centrados. Focado, a moldura acende.
      if (rows[r].seeAll) {
        int c = rows[r].n;
        float f = (*cardFocus(r,c));
        float esc = 1.0f + scaleOf(kind) * f;
        float w = lw * esc, h = artH * esc;
        float cx = settings_content_x() + c * step - scrollX[r] + lw * 0.5f;
        float cy = cardY + artH * 0.5f;
        if (cx > -lw * 1.5f && cx < NV_SCREEN_W + lw) {
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // O foco pode aumentar o card. No 4:3 ele nao pode subir sobre o
          // titulo da fileira; a expansão acontece para baixo, preservando a
          // separação visual da referência.
          if (kind == ROW_HIGHLIGHT_SQUARE && py < cardY) py = cardY;
          float radius = radiusOf(w, h);
          GfxRect r0 = { px, py, w, h };
          targetCard(px, py, w, h, r, c);
          float lum = 0.06f + 0.10f * f;
          gfx_color(r0, radius, 1, 1, 1, lum);
          gfx_rect(r0, 0, GFX_RING, 0, 2.0f / h, 0, radius,
                   1, 1, 1, (0.12f + 0.70f * f));
          { TxtLine ls = txt_line(TXT_TITLE2, "\xe2\x86\x92",
                                    236, 237, 242, 255);
            TxtLine lr = txt_line(TXT_COND_ROW_TITLE, "See all",
                                    f > 0.5f ? 255 : 190, f > 0.5f ? 255 : 194,
                                    f > 0.5f ? 255 : 203, 255);
            float block = ls.h + 14.0f + lr.h;
            float by = py + (h - block) * 0.5f;
            txt_draw_alpha(ls, px + (w - ls.w) * 0.5f, by, 0.95f);
            txt_draw_alpha(lr, px + (w - lr.w) * 0.5f,
                               by + ls.h + 14.0f, 1.0f); }
        }
      }

      if (rows[r].schedule) drawTrackSchedule(r, y + NV_LEGACY_ROW_HEAD_H, lw, step);
      // One fade-in per row, once ALL its cards are answered: badges never
      // trickle in card by card (available.h).
      const float availAlpha = lineAvailAlpha(r, now);
      for (int pass = 1; pass < 2; pass++) {
        int first,end_pos;
        cardWindow(r,rows[r].n,&first,&end_pos);
        for (int c = first; c < end_pos; c++) {
          float f = (*cardFocus(r,c));
          if (pass == 0 && f < 0.01f) continue;
          float esc = 1.0f + scaleOf(kind) * f;
          float w = lw * esc, h = artH * esc;
          // EXPANSAO EM REPOUSO. `abre` so e diferente de zero no card focado
          // desta fileira; os DEPOIS dele sao empurrados pela mesma medida.
          //
          // A altura nao entra na conta: na referencia ela nao muda, e o card
          // cresce so para a direita a partir de uma borda esquerda parada.
          float opens = expOf(r, c);
          float widthIsOpen = artH * esc * NV_EXP_ASPECT;
          // Cascata: atraso pela coluna VISIVEL, nao pela absoluta — a
          // fileira rolada ate a coluna 20 entra pelo primeiro card da tela.
          float enters = 1.0f;
          if (rowEntersEm[r]) {
            int c0 = step > 0.0f ? (int)(scrollX[r] / step) : 0;
            int order = c - c0;
            if (order < 0) order = 0;
            if (order > NV_ENTERS_MAX_COL) order = NV_ENTERS_MAX_COL;
            enters = reveal_enters(rowEntersEm[r], order * NV_ENTERS_STEP_MS, now);
          }
          gfx_opacity_group = groupRow * enters;
          float pushes = 0.0f;
          // O empurrao e medido no card aberto COM a escala de foco dele, nao
          // no de escala 1: o aberto mede artH*escF*16/9 e o empurrao contava
          // artH*16/9 — faltavam (escF-1)*artH*16/9 ≈ 40 px, e o vizinho da
          // direita ficava por baixo do aberto ("alguns cards quando abrem
          // ficam por cima do outro", 20/09/2026). Com o vizinho empurrado
          // pela medida certa sobra so a folga normal de um card focado.
          pushes = pushesExp(r, c, lw, artH);
          if (opens > 0.0f) w = lw * esc + (widthIsOpen - lw * esc) * opens;
          float cx = settings_content_x() + c * step - scrollX[r] + lw * 0.5f
                   + pushes + (w - lw * esc) * 0.5f;
          // Sem levantamento: no web o card focado nao sai do lugar. O que
          // desloca aqui e so a cascata de entrada, e so enquanto ela dura.
          float cy = cardY + artH * 0.5f + (1.0f - enters) * NV_ENTERS_DY;
          if (cx < -lw * 1.5f || cx > NV_SCREEN_W + lw) continue;
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // O foco pode aumentar o card. No 4:3 ele nao pode subir sobre o
          // titulo da fileira; a expansão acontece para baixo, preservando a
          // separação visual da referência.
          if (kind == ROW_HIGHLIGHT_SQUARE && py < cardY) py = cardY;

          if (pass == 0) {
            // Sem sombra. Ela existia para separar o card do fundo, mas sobre
            // arte colorida vira um halo escuro em volta do item focado — e o
            // aparelho nao tem isso: la o foco se marca por escala e brilho.
            (void)f;
            continue;
          }
          targetCard(px, py, w, h, r, c);

          const int idxCat = rowItemIndex(&rows[r], c);
          if(kind==ROW_TOP10 && rows[r].stackN) {
            // Sem placa de fundo: os cartazes empilhados ja formam o card.
            int count=rows[r].stackN<6?rows[r].stackN:6;
            for(int k=0;k<count;k++) {
              const CatItem *it=cat_item_exact(idxCat+k);if(!it)continue;
              GfxRect pr={px+20+k*78,py+18,178,h-72};
              const char *pa=art_by_format(it,0);
              GLuint tx=pa?tex_get_larg(pa,178):0;
              if(tx){gfx_tex_aspect_current=tex_aspect(pa);gfx_rect(pr,tx,GFX_CARD,0,0,0,.055f,1,1,1,1);gfx_tex_aspect_current=0;}
              else drawArtMissing(pr,.055f,it,1);
            }
            txt_draw(txt_line(TXT_COND_CAPTION,"TOP 100   ·   Explore the first 10",242,235,248,255),px+24,py+h-42);
            if(focus.row==r)hasItemFocus=0;
            continue;
          }
          if(kind==ROW_SOCIAL && rows[r].ini<0) {
            GfxRect b={px,py,w,h};
            gfx_color(b,.055f,.115f,.09f,.15f,1);
            if(f>.01f)gfx_rect(b,0,GFX_RING,0,.008f,0,.055f,.95f,.93f,.99f,f);
            txt_draw(txt_line_cut(TXT_COND_CALLOUT,"Among friends",240,234,248,255,w-48),px+24,py+24);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"No activity available right now.",195,183,211,255,w-48),px+24,py+91);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"Follow people on Trakt to discover more.",195,183,211,255,w-48),px+24,py+126);
            txt_draw(txt_line_cut(TXT_COND_CAPTION,"OK · Check connection",240,231,250,255,w-48),px+24,py+h-50);
            if(focus.row==r)hasItemFocus=0;
            continue;
          }
          const CatItem *cItem = cat_item_exact(idxCat);
          if(kind==ROW_SOCIAL && cItem) {
            if(focus.row==r)hasItemFocus=0;
            // A atividade social precisa de contexto, nao de um segundo hero.
            // Sem painel e sem contorno: o palco neutro da home faz o trabalho
            // de fundo. A imagem tem um papel editorial menor, thumbnail da
            // obra, enquanto autoria e acao respiram diretamente na tela.
            const float contentTop=py+24.0f;
            const float contentBase=py+h-24.0f;
            const float artW=134.0f;
            const float artX=px+w-24.0f-artW;
            const char *thumbPath=cItem->poster[0]?cItem->poster:
                                  (cItem->backdrop[0]?cItem->backdrop:NULL);
            if(thumbPath){GLuint thumb=tex_get_larg(thumbPath,artW);
              if(thumb){GfxRect tr={artX,contentTop,artW,contentBase-contentTop};
                gfx_tex_aspect_current=tex_aspect(thumbPath);
                gfx_rect(tr,thumb,GFX_CARD,0,0,0,.055f,0,0,0,1);gfx_tex_aspect_current=0;
              }
            }
            // Avatar maior e centralizado na mesma faixa vertical da arte.
            // O eixo comum deixa a composicao com cara de ficha editorial,
            // em vez de avatar solto no topo e thumbnail separado embaixo.
            float d=120.0f, ax=px+24.0f, ay=py+(h-d)*.5f;
            GfxRect avatar={ax,ay,d,d};
            GLuint photo=cItem->socialAvatar[0]?tex_get_larg(cItem->socialAvatar,220):0;
            // O foco e um disco atras da imagem, nunca um stroke por cima.
            // Assim as duas circunferencias compartilham o mesmo centro e o
            // aro permanece uniforme inclusive no limite superior da fileira.
            float pad=5.0f*f;
            if(f>.01f)gfx_rect(avatar,0,GFX_DISK,0,0,0,0,.96f,.96f,.98f,f);
            GfxRect core={ax+pad,ay+pad,d-pad*2,d-pad*2};
            gfx_rect(core,0,GFX_DISK,0,0,0,0,.15f,.16f,.18f,1);
            if(photo){gfx_tex_aspect_current=tex_aspect(cItem->socialAvatar);
              gfx_rect(core,photo,GFX_AVATAR,0,0,0,0,1,1,1,1);gfx_tex_aspect_current=0;}
            else {char initial[8]="?";const char *name_str=cItem->socialName[0]?cItem->socialName:cItem->country;
              if(name_str[0]){size_t z=1;while(z<4 && (name_str[z]&0xc0)==0x80)z++;memcpy(initial,name_str,z);initial[z]=0;}
              TxtLine l=txt_line(TXT_TITLE2,initial,235,236,240,255);txt_draw(l,ax+(d-l.w)*.5f,ay+(d-l.h)*.5f);}
            float tx=ax+d+24.0f,tw=thumbPath?artX-tx-24.0f:w-192.0f;
            TxtLine name_str=txt_line_cut(TXT_COND_CW_TITLE,cItem->socialName[0]?cItem->socialName:cItem->country,245,245,247,255,tw);
            txt_draw(name_str,tx,contentTop);
            TxtLine action=txt_line_cut(TXT_MINI,cItem->socialAction[0]?i18n(cItem->socialAction):cItem->provName,181,185,196,255,tw);
            txt_draw(action,tx,contentTop+38.0f);
            TxtLine title_text=txt_line_cut(TXT_COND_CW_META,cItem->title_text,228,231,239,255,tw);
            txt_draw(title_text,tx,contentTop+92.0f);
            TxtLine ep=txt_line_cut(TXT_MINI,cItem->season?cItem->direction:i18n("Filme"),181,185,196,255,tw);
            txt_draw(ep,tx,contentTop+130.0f);
            TxtLine source2=txt_line_cut(TXT_MINI,cItem->provName[0]?cItem->provName:"Trakt",155,161,174,255,tw);
            txt_draw(source2,tx,contentBase-14.0f);
            if(f>.1f){TxtLine see=txt_line(TXT_MINI,"View profile",235,237,244,255);txt_draw_alpha(see,tx,contentBase-40.0f,f);}
            continue;
          }
          const char *path_str = NULL;
          // Card DEITADO pede arte deitada. No web o poster do card landscape sai
          // de `landscapePoster` -> `background` -> `backdrop` -> `poster`
          // (homeScreen.js:3155), nao do poster 2:3 — usar o retrato aqui faria o
          // shader recortar a cabeca de todo mundo para caber em 16:9.
          // Aberto, o card mostra a arte DEITADA: e para isso que ele abre.
          // A troca acontece na metade do caminho, quando a moldura ja tem
          // largura de 16:9 e o retrato comecaria a ser recortado feio.
          path_str = (kind == ROW_CONTINUE || kind == ROW_RET)
                      ? art_resume_of_item(cItem)
                      : art_by_identity(idxCat, opens > 0.5f || landscape);

          // `!focusHero` E A CONDICAO QUE FALTAVA AQUI, e e o mesmo defeito que
          // o anel de foco ja tinha resolvido dez linhas acima (linha 1747).
          //
          // Com o destaque focado, `foco` continua apontando para a fileira 0,
          // coluna 0 — ele nao e zerado, para que descer devolva a pessoa ao
          // lugar de onde ela saiu. Este bloco roda DEPOIS do destaque no mesmo
          // quadro (cards sao desenhados abaixo dele), entao ele sobrescrevia
          // o itemFocus que o destaque tinha acabado de preencher.
          //
          // Efeito relatado pelo dono: "o hero sempre seleciona o primeiro
          // filme, nao importa qual apareca". Era literal — o OK abria sempre
          // o primeiro card da primeira fileira, porque foi ele o ultimo a
          // escrever em itemFocus antes de app.c ler.
          if (!focusHero && focus_index(&focus, r, c)) {
            GfxRect here = { px, py, w, h };
            itemFocus.idx_ = idxCat;
            itemFocus.rect   = here;
            itemFocus.art_img   = path_str;
            itemFocus.title_text = cItem ? cItem->title_text : NULL;
            itemFocus.genre_name = cItem ? cItem->genre_name : NULL;
            itemFocus.meta   = cItem ? cItem->meta : NULL;
            hasItemFocus = 1;
          }
          // Pede pela largura REAL do card: e esta fileira que multiplica.
          // Com o teto unico de 640 cada poster custava 2,4 MB e o cache
          // estourava com ~40 texturas, despejando o que ainda estava na tela.
          GLuint t = path_str ? tex_get_larg(path_str, w) : 0;
          // ARTE CHEGANDO: so esvanece quem foi visto esperando (reveal.h).
          float aArt = reveal_art(cardReveal(r,c), t != 0, now);
          // ANEL DE FOCO: 4 px de #FFFFFF, POR FORA da arte.
          //
          // Era 2 px de #f5f5f5, tirado do `box-shadow` do app WEB. MEDIDO no
          // aparelho de referencia (TCL, mesmo card, mesma fileira): 4 px
          // solidos de #FFFFFF, x 102->105 sem rampa. O nosso media 2 px com
          // antialias (#A1A1A2 -> #C6C6C7 -> #E3E3E4 -> #F3F3F3) e a rampa ja
          // entrava na arte.
          //
          // A 3 m de distancia, 2 px cinza-suave contra 4 px branco solido e a
          // diferenca entre ver onde se esta e procurar o foco na tela. O mesmo
          // valor aparece em card de episodio e botao de detalhe na referencia:
          // e UM numero para o app inteiro (NV_DETW_RING ja valia 4 e so era
          // usado no detalhe).
          float radius = radiusOf(w, h);
          // 1.6 FOCUS GLOW (Settings > Appearance > Brilho no foco): a soft
          // shadow under the focused card plus a halo in the accent colour
          // (the live art colour with the dynamic theme). Two GFX_SHADOW quads
          // for ONE card, so the fill cost is a fraction of a screen.
          if (f > 0.01f && settings_focus_glow()) {
            float ar, ag, ab; settings_accent(&ar, &ag, &ab);
            float g = h * 0.14f;
            GfxRect shadow = { px - g * 0.6f, py + g * 0.5f, w + g * 1.2f, h + g * 1.1f };
            gfx_rect(shadow, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.55f * f);
            GfxRect halo = { px - g, py - g, w + g * 2.0f, h + g * 2.0f };
            gfx_rect(halo, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.30f * f);
          }
          if (f > 0.01f && settings_border_focus()) {
            GfxRect border = { px - NV_RING_FOCUS, py - NV_RING_FOCUS,
                              w + NV_RING_FOCUS * 2, h + NV_RING_FOCUS * 2 };
            float ar, ag, ab; settings_accent(&ar, &ag, &ab);
            // RAIO DE FORA = raio do cartaz + espessura do anel, em pixels,
            // normalizado pelo lado menor DA BORDA. Passar o `raio` do cartaz
            // direto dava um canto de fora mais fechado que o de dentro — as
            // "pontas feias" da foto do dono (21/09/2026); e a conta que a
            // fileira de colecoes ja fazia.
            { float smaller = w < h ? w : h;
              gfx_color(border, (radius * smaller + NV_RING_FOCUS) / (smaller + 2 * NV_RING_FOCUS),
                      ar, ag, ab, f); }
          }
          GfxRect card = { px, py, w, h };
          // 1.6 dimming of unfocused cards, as a TINT inside the card shader
          // (frame-time pass, 1.6.14): the old dark veil was one more
          // card-sized quad per card, ~0.8 screens of extra fill on Home.
          float inkOutside = 1.0f - NV_DARKENS_OUTSIDE * darkenFocus * (1.0f - f);
          // CARD SEM ARTE: superficie solida, nao o vazio. Sem isto o card
          // ficava da cor do fundo — MEDIDO: #242429 sobre #252629, diferenca
          // de (1,2,0), contraste 1,0:1. Era literalmente invisivel, e foi a
          // origem da queixa "nao aparecem todos os posteres": eles apareciam,
          // do tom exato do fundo. A referencia desenha #2C2C2C na caixa exata.
          if (t) {
            // SEM PARALAXE OSCILANTE no card focado.
            //
            // Havia aqui um sen/cos do relogio deslocando a arte do card em
            // foco para sempre — um "respirar" estilo tvOS. A referencia NAO
            // tem isso, e a prova e direta: o screenrecord do aparelho so
            // escreve quadro quando algo muda na tela, e depois de a navegacao
            // assentar ele ficou 1,8 s e 2,4 s SEM EMITIR UM UNICO QUADRO, em
            // duas gravacoes diferentes. Tela parada de verdade, nao "quase".
            //
            // Alem de nao existir la, era o pior tipo de animacao para esta
            // GPU: obrigava a redesenhar a fileira inteira em todo quadro para
            // sempre, e o custo dominante aqui e fill rate.
            // A variante 4:3 deve ocupar a moldura inteira. GFX_CARD tem um
            // fallback contain para posters servidos por catálogos deitados;
            // aqui a forma já foi escolhida como editorial, então o recorte
            // cover é intencional e fica limitado a esta opção.
            gfx_card_force_cover_current = kind == ROW_HIGHLIGHT_SQUARE ? 1.0f : 0.0f;
            gfx_tex_aspect_current = tex_aspect(path_str);
            // O esqueleto fica por baixo so enquanto a arte esvanece: um
            // desenho do tamanho do card por ~220 ms, e depois nenhum.
            if (aArt < 0.999f)
              gfx_color(card, radius, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                      NV_COLOR_SKELETON_B, 1.0f);
            // PORTRAIT <-> LANDSCAPE ART CROSSFADES while the card opens or
            // closes (abre 0.25..0.75) instead of flipping at 0.5: the flip
            // was a visible pop in the middle of the motion.
            if (opens > 0.25f && opens < 0.75f && !landscape && kind != ROW_CONTINUE &&
                kind != ROW_RET) {
              const char *pRet = art_by_identity(idxCat, 0);
              const char *pGave = art_by_identity(idxCat, 1);
              GLuint tRet = pRet ? tex_get_larg(pRet, w) : 0;
              GLuint tGave = pGave ? tex_get_larg(pGave, w) : 0;
              if (tRet && tGave && tRet != tGave) {
                float k = anim_smooth((opens - 0.25f) / 0.5f);
                gfx_tex_aspect_current = tex_aspect(pRet);
                gfx_rect(card, tRet, GFX_CARD, f, 0.0f, 0.0f, radius, inkOutside, inkOutside, inkOutside, aArt);
                t = tGave; path_str = pGave;
                gfx_tex_aspect_current = tex_aspect(pGave);
                aArt *= k;
              }
            }
            if (!focusHero && focus_index(&focus, r, c)) gfx_sweep_current = sweepFocus;
            // Trailer in the expanded poster: hole first, art fades over it.
            if ((opens >= 0.98f || (trailerNoExpand(r) && expWaited)) &&
                r == expRow && c == expColumn) {
              posterRect = card; posterRectEm = now;
              posterTex = t; posterTexAsp = tex_aspect(path_str); posterRadius = radius;
              if (posterFade > 0.005f && r == posterRow && c == posterCol) {
                gfx_hole_radius(card, radius);
                aArt *= 1.0f - posterFade;
              }
            }
            // The poster we just left: the video shows through the shrinking
            // card while the art fades back in over it.
            if (posterLeaving && posterFade > 0.005f && r == posterLeavesRow && c == posterLeavesCol) {
              gfx_hole_radius(card, radius);
              aArt *= 1.0f - posterFade;
            }
            gfx_rect(card, t, GFX_CARD, f, 0.0f, 0.0f,
                     radius, inkOutside, inkOutside, inkOutside, aArt);
            gfx_sweep_current = 0.0f;
            gfx_tex_aspect_current = 0.0f;
            gfx_card_force_cover_current = 0.0f;
          } else {
            // CARD SEM ARTE: superficie SOLIDA e visivel, nao o vazio.
            //
            // Aqui era #242429 (0.14,0.14,0.16) — MEDIDO contra o fundo que
            // havia entao, #252629: diferenca de (1,2,0), contraste 1,0:1. O
            // card existia e era literalmente invisivel, e essa foi a origem da
            // queixa "nao aparecem todos os posteres". Eles apareciam, do tom
            // exato do fundo, e o unico sinal era o anel de foco em volta de um
            // retangulo vazio — que le como QUEBRADO, nao como carregando.
            //
            // A referencia usa #2C2C2C sobre #0D0D0D: luminancia ~22x a do
            // fundo, impossivel nao ver.
            //
            // CARREGANDO NAO E INDISPONIVEL. Enquanto o cache nao disse que a
            // arte falhou, o card mostra o esqueleto com a luz passando e o
            // nome; "Arte indisponivel" fica para quando ela nao vem mesmo.
            missingNoName = (kind == ROW_CONTINUE || kind == ROW_RET);
            if (path_str && !tex_failed(path_str)) drawLoading(card, radius, cItem);
            else drawArtMissing(card, radius, cItem, 1.0f);
            missingNoName = 0;
          }
          // SELO DE ASSISTIDO: disco branco com um "v" escuro, no canto
          // superior direito do poster. A referencia o tem e nos nao tinhamos
          // indicador nenhum na home — sem ele nao da para varrer uma fileira e
          // ver o que ja foi visto, que e o principal uso da tela.
          //
          // >= 90% e "visto", nao 100%: quase ninguem assiste os creditos, e o
          // proprio player ja arredonda para o fim quando falta menos de um
          // minuto (player_end). Marcar so em 100% deixaria de fora
          // justamente o que acabou de ser assistido.
          //
          // MEDIDO no web (.title-watched-badge, components.css:4744): disco de
          // 34 px a 14 px do canto, fundo na COR DE REALCE (--secondary-color),
          // icone de 28 px em on-secondary. Tamanho FIXO, nao proporcional ao
          // card: era `w * 0.16`, e no card aberto (w ~730) virava um disco de
          // 117 px — a "badge" que o dono fotografou e perguntou o que era.
          //
          // O "v" e o icone check.png (art/icones, com o .svg ao lado), nao
          // dois retangulos: gfx_rect nao gira, e os dois tracos horizontais
          // liam como um traco "—", nao como um check. Nao e o visto.png: esse
          // e um OLHO, o do botao "marcar como visto" do detalhe, e no disco
          // de 34 px virava um olho sobre o poster.
          // OR WATCHED ON TRAKT / THE ACCOUNT / MARKED HERE (cat_historico):
          // a movie watched years ago has no progress on this TV, and Roro's
          // The Dark Knight and Shawshank had no check though Trakt lists
          // them (2026-12-08). A series counts once every aired episode is
          // watched (trakt_watched.c). cat_item_watched also looks under the
          // card's TMDB id (TMDB-based rows key cards "tmdb:<n>").
          // Shared with Search, Discover and See all (card_label.c).
          if (cItem && kind != ROW_CONTINUE)
            card_watched_draw(cItem, px, py, w, 1.0f);

          // `cardDepthEnabled` mais o interruptor por secao: `cardDepthPosters`
          // nas fileiras de catalogo, `cardDepthContinueWatching` na primeira.
          drawDepth(card, radius,
                              kind == ROW_CONTINUE ? settings_depth_cw()
                                                       : settings_depth_posters());
          // 1.6: whatever is not in focus steps back a little (Settings >
          // Appearance > Escurecer o que nao esta em foco). The veil follows
          // the card's own focus spring, so it eases instead of flipping.
          // Cards with art are dimmed by the tint above; only the artless
          // ones still need the veil.
          if (!t && darkenFocus > 0.01f && f < 0.99f)
            gfx_color(card, radius, 0, 0, 0, NV_DARKENS_OUTSIDE * darkenFocus * (1.0f - f));

          // --- posterLabelsEnabled ---------------------------------------
          // Card DEITADO: a legenda vai DENTRO da moldura, sobre um degrade que
          // cobre 54% da altura, com 14 de recuo lateral e 12 da base
          // (.home-poster-landscape-copy). Card EM PE: vai ABAIXO do poster, num
          // bloco de 74 de altura com 8 de padding no topo (.home-poster-copy).
          if (kind != ROW_CONTINUE && kind != ROW_RET && !editorial(kind) && settings_labels_poster() && cItem) {
            const char *name_str = cItem->title_text[0] ? cItem->title_text : NULL;
            const char *sub  = cItem->genre_name[0] ? cItem->genre_name : NULL;
            if (landscape && name_str) {
              GfxRect veil = { px, py + h * (1.0f - NV_LAND_VEIL), w, h * NV_LAND_VEIL };
              gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.80f);
              float maxW = w * NV_LAND_COPY_MAXW;
              float bx = px + NV_LAND_COPY_PAD;
              TxtLine tn = txt_line_cut(TXT_COND_CAPTION, name_str, 245, 246, 250, 255, maxW);
              if (sub) {
                TxtLine ts = txt_line_cut(TXT_MINI, sub, 200, 202, 210, 255, maxW);
                txt_draw_alpha(ts, bx, py + h - NV_LAND_COPY_BASE - ts.h, 0.85f);
                txt_draw_alpha(tn, bx,
                                   py + h - NV_LAND_COPY_BASE - ts.h - 4.0f - tn.h, 0.98f);
              } else {
                txt_draw_alpha(tn, bx, py + h - NV_LAND_COPY_BASE - tn.h, 0.98f);
              }
            } else if (labelOutside && name_str) {
              float bx = px + NV_POSTER_COPY_PADX;
              float by = py + h + NV_POSTER_COPY_PADT;
              float maxW = w - NV_POSTER_COPY_PADX * 2.0f;
              // 16/500 e 13/400 rgba(255,255,255,.7) — os corpos de
              // .home-poster-title e .home-poster-subtitle.
              TxtLine tn = txt_line_cut(TXT_COND_CAPTION2, name_str, 245, 246, 250, 255, maxW);
              txt_draw_alpha(tn, bx, by, 0.98f);
              if (sub) {
                TxtLine ts = txt_line_cut(TXT_MINI, sub, 255, 255, 255, 255, maxW);
                txt_draw_alpha(ts, bx, by + tn.h + 2.0f, 0.70f);
              }
            }
          }

          if(kind==ROW_TOP10) {
            char rank[8];snprintf(rank,sizeof rank,"%d",c+1);
            TxtLine number=txt_line(TXT_RANK,rank,240,241,245,255);
            TxtLine ink=txt_line(TXT_RANK,rank,16,17,20,255);
            float nx=px-12,ny=py+h-number.h-8;
            for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)
              txt_draw(number,nx+dx,ny+dy);
            txt_draw(ink,nx,ny);
          }

          if (kind == ROW_CONTINUE || kind == ROW_RET)
            resume_draw(cItem, card, radius);

          // 4. DESTAQUE: titulo e metadados DENTRO da arte, sobre um veu
          // escuro na base — como o Apple TV faz. O titulo faz o papel do logo
          // embutido na arte-chave, que nos nao temos (o TMDB nem sempre tem
          // logo; quando tiver, entra aqui no lugar do texto).
          // CARD ABERTO: veu na base e o LOGO do titulo, como na TCL.
          //
          // O logo e nao o nome escrito com a fonte da interface: cada producao
          // tem tipografia propria, e escrever "The Pitt" em Inter apaga
          // justamente o que faz o titulo ser reconhecido de longe. Sem logo no
          // catalogo o card fica so com a arte — melhor que um nome generico
          // por cima dela.
          // FAIXA DE DECISAO no card aberto (pedido do dono, 20/09/2026:
          // "quando abrir o card, mais informacoes — nota, se subiu ou caiu
          // no trending, coisas uteis para tomada de decisao"). Canto INFERIOR
          // DIREITO, oposto ao logo, sobre o mesmo veu: selo IMDb + nota,
          // ano/temporadas, classificacao e a VARIACAO na fileira desde a
          // ultima visita (trend.h): ↑n verde, ↓n vermelho, "Novo" na cor
          // de realce. Sem historico ainda, sem chip — nada de inventar.
          // Progresso em andamento vira um fio na base do card.
          if (opens > 0.01f && cItem) drawTrackIsOpen(cItem, r, px, py, w, h, esc, opens);
          if (opens > 0.01f && cItem && cItem->logo[0]) {
            // Largura pedida pela tela, nao o teto generico de 640: o logo
            // nunca passa de ~65% do card, e decodificar o arquivo inteiro
            // so para encolher depois era cache e tempo jogados fora.
            const char *urlL = hero_art_logo_session_larg(cItem, w * 0.65f);
            GLuint tl = tex_get_larg(urlL, w * 0.65f);
            if (tl) {
              float pad = 34.0f * esc;
              float ap = tex_aspect(urlL);
              float hL, wL, maxW;
              // O veu ja saiu em drawTrackIsOpen, o mesmo para o logo e
              // para a faixa.
              // SEM CHUTE DE ASPECTO. O fallback de 4.0 que estava aqui
              // desenhava um retangulo mais largo que a imagem, e o modo de
              // cartao RECORTA o que sobra — o "REACHER" saia com as duas
              // pontas cortadas. Sem medida do arquivo, nao desenha.
              if (ap <= 0.0f) { tl = 0; }
              // Largura MANDA, altura sai dela: assim o retangulo tem sempre o
              // aspecto da imagem e o recorte nunca acontece.
              //
              // MEDIDO na TCL no card aberto: logo de 163 px num card de 565
              // (29% da largura) e 66 de altura num card de 320 (21%). O teto de
              // altura existe para logo quadrado nao virar um bloco.
              maxW = w * 0.30f;
              wL = maxW; hL = wL / ap;
              if (hL > h * 0.22f) { hL = h * 0.22f; wL = hL * ap; }
              // GFX_BRAND/GFX_TEXT, NAO GFX_CARD. O modo de cartao e para
              // ARTE: ele faz cover com 3% de over-scan de proposito (a margem
              // de parallax) e descarta o alfa da textura. Num logo isso corta
              // as duas pontas — o "REACHER" saia como "EACHE" — e ainda pinta
              // de preto onde deveria ser transparente.
              //
              // O par certo ja existia no projeto, na fileira de destaque:
              // tex_brand_dark decide se a forma vem do alfa (logo claro) ou
              // do desenho (logo escuro). Reusado aqui em vez de reinventado.
              if (tl) { GfxRect rl = { px + pad, py + h - pad - hL, wL, hL };
                GfxMode m = tex_brand_dark(urlL) ? GFX_BRAND : GFX_TEXT;
                gfx_tex_aspect_current = 0.0f;
                gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, opens); }
            }
          }

          if (editorial(kind)) {
            GfxRect veil = { px, py, w, h };
            gfx_rect(veil, 0, GFX_VEIL, 0, 0, 0, radius, 0, 0, 0, 0.88f);


            // Logo do titulo, como no aparelho: cada producao tem tipografia
            // propria, e escrever o nome com a fonte da interface apaga isso.
            const CatItem *ci = cItem;
            const char *urlCl = ci ? hero_art_logo_session_larg(ci, w * .65f) : NULL;
            GLuint tlogo = urlCl ? tex_get_larg(urlCl, w * .65f) : 0;
            // Sem dado, sem texto — nao a lista de demonstracao que ficava
            // aqui e carimbava nome e genero de outro titulo no card.
            const char *name_str   = (ci && ci->title_text[0]) ? ci->title_text : NULL;
            const char *genre_name = (ci && ci->genre_name[0]) ? ci->genre_name
                                : ci ? i18n(!strcmp(ci->kind, "series") ? "TV Show" : "Filme") : NULL;
            TxtLine tg = genre_name
                        ? txt_line_cut(TXT_COND_HERO_META, genre_name, 226, 228, 233, 255, w - 64)
                        : (TxtLine){ 0, 0, 0 };

            float pad = (kind == ROW_HIGHLIGHT || kind == ROW_HIGHLIGHT_SQUARE)
                      ? 28.0f : 22.0f;
            float base = py + h - pad;
            float yMeta = base - tg.h;
            float hTitle;
            if (tlogo) {
              float ap = tex_aspect(urlCl);
              if (ap <= 0.0f) ap = 4.0f;
              hTitle = h * .22f;
              float wTitle = hTitle * ap, maxW = w * .65f;
              if (wTitle > maxW) { wTitle = maxW; hTitle = wTitle / ap; }
              GfxRect rl = { px + pad, yMeta - hTitle - 10.0f, wTitle, hTitle };
              gfx_tex_aspect_current = 0.0f;
              { GfxMode m = tex_brand_dark(urlCl) ? GFX_BRAND : GFX_TEXT;
              gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1, 1.0f); }
            } else if (name_str) {
              TxtLine tn = txt_line_cut(TXT_COND_CW_TITLE, name_str, 245, 246, 249, 255, w - pad*2);
              hTitle = (float)tn.h;
              txt_draw(tn, px + pad, yMeta - hTitle - 10.0f);
            } else {
              hTitle = 0.0f;
            }
            if (genre_name) txt_draw(tg, px + pad, yMeta);

            // Selo etario vermelho, a direita da linha de genero. SO COM VALOR:
            // o "16" de reserva que estava aqui carimbava uma faixa etaria em
            // todo card sem classificacao, e o selo vermelho tem cara de aviso
            // oficial — e o mesmo defeito do "14" cravado em discovery.c, so
            // que na home.
            if (ci && ci->age_rating[0] && tg.w + BADGE_H + 24.0f < w - pad*2) {
              char clas[8];
              // "A" only before a bare Brazilian age ("14" -> "A14"); US
              // ratings from Trakt/TMDB stay as they are ("PG-13", not "APG-13").
              snprintf(clas, sizeof clas, "%s%s",
                       (ci->age_rating[0] >= '0' && ci->age_rating[0] <= '9') ? "A" : "",
                       ci->age_rating);
              { float bx = px + pad + tg.w + (genre_name ? 14.0f : 0.0f);
                badge_draw(bx, yMeta + (tg.h - BADGE_H) * 0.5f, clas,
                               BADGE_NEUTRAL, 0.95f); }
            }
          }

          // AVAILABILITY: best resolution through the addons, or "No sources",
          // top-left over the art (available.h). Last, so the open card's
          // veil and the depth sheen don't dim it.
          if (cItem) avail_draw(cItem, px, py, w, f,
                                   availAlpha * (1.0f - 0.55f * darkenFocus * (1.0f - f)));
          // NEW EPISODE of a followed series (new_episode.h), bottom centre. The
          // resume rows already say which episode is next; the open card
          // hands the bottom over to its logo and facts.
          if (cItem && kind != ROW_CONTINUE && kind != ROW_RET && !editorial(kind))
            new_episode_draw(cItem, px, py, w, h, 1.0f - opens);
        }
      }
    }
    y += headRow(r) + heightTotalRow(r) + rowGap();
  }

  // AVAILABILITY PRELOAD: every row, nearest to the focus first: the focused
  // row outward from the focused card, then the rows above/below it in order
  // of distance (available.h). Only while the focus rests.
  { int sig = focusHero ? -1 : focus.row * 1000 + focus.column;
    if (!see_all_is_open() && avail_wants_candidates(now, sig)) {
      int fr = focusHero ? 0 : focus.row, fc = focusHero ? 0 : focus.column;
      for (int r = 0; r < nRows; r++) {
        int n = rows[r].n < NV_AVAIL_COLUMNS ? rows[r].n : NV_AVAIL_COLUMNS;
        if (rows[r].kind == ROW_CATALOGS) continue;
        for (int c = 0; c < n; c++) {
          int dr = r > fr ? r - fr : fr - r;
          int dc = r == fr ? (c > fc ? c - fc : fc - c) : c;
          avail_candidate(cat_item_exact(rowItemIndex(&rows[r], c)), dr * 100 + dc);
        }
      }
      avail_step();
    } }

  // DEPOIS DA ULTIMA FILEIRA: o aviso de que ha mais catalogo do que caberia.
  //
  // O limite de fileiras corta o que e PEDIDO pela rede, e isso e deliberado
  // (sete fileiras tem de custar sete GET). O que NAO pode acontecer e a pessoa
  // perder uma fileira que ela tinha e nao ter como saber por que — foi o relato
  // do issue #11: "recommended no longer showing up like before".
  //
  // AQUI e nao no topo: e onde quem procura a fileira que faltou vai parar. A
  // rolagem e mirada na fileira em foco, entao esta linha aparece justamente
  // quando o foco chega na ultima, com ~160 px de sobra abaixo dela.
  //
  // O texto diz O CAMINHO e nao so o fato. "Ha mais catalogos" sem dizer onde
  // mudar seria informar e nao resolver.
  { int outside = desc_catalogs_outside() + cutByLimit;
    if (outside > 0 && nRows > 0) {
      char notice[160];
      snprintf(notice, sizeof notice,
               outside == 1 ? i18n("Room for %d more row here")
                         : i18n("Room for %d more rows here"), outside);
      TxtLine l = txt_line(TXT_COND_CAPTION, notice, 196, 199, 208, 255);
      txt_draw_alpha(l, settings_content_x(), y, 0.92f);
      { TxtLine c = txt_line(TXT_COND_CAPTION2,
                               "Settings  ·  Home rows  ·  Row limit",
                               150, 152, 160, 255);
        txt_draw_alpha(c, settings_content_x(), y + l.h + 6.0f, 0.92f); }
    } }

  // PERGUNTA DE SAIDA. Fica por cima de tudo e some sozinha em 3 s; o segundo
  // Voltar dentro da janela e que fecha (ver home_event).
  if (quitAskedEm && SDL_GetTicks() - quitAskedEm <= HOME_QUIT_MS) {
    TxtLine t = txt_line(TXT_COND_CAPTION,
                           "Press Back again to exit the app",
                           232, 234, 240, 255);
    GfxRect box = { (NV_SCREEN_W - t.w - 56.0f) * 0.5f, NV_SCREEN_H - 118.0f,
                      t.w + 56.0f, t.h + 28.0f };
    gfx_color(box, 14.0f / box.h, 0.10f, 0.10f, 0.12f, 0.96f);
    txt_draw_alpha(t, box.x + 28.0f, box.y + 14.0f, 0.98f);
  }

  gfx_opacity_group=1;
  // DEVOLVE O REBORDO ao sair: a variavel e global e o detalhe, a busca e a
  // biblioteca desenham GFX_CARD tambem. O ajuste e "na Home", entao ele nao
  // pode vazar para as outras telas — mesma disciplina de gfx_opacity_group
  // logo acima.
  gfx_border_focus_current = 1.0f;
  gfx_no_crop();
}

// Rede de seguranca, nao o gatilho principal. Numa TV o app raramente sai por
// aqui: a tecla Home do controle mata o processo e este caminho nao roda. Por
// isso a gravacao de verdade e a de repouso, em home_update; esta so pega o
// caso em que a pessoa moveu o foco e saiu antes de completar o repouso.
// Nada a gravar (#95): a posicao na home vive so enquanto o app esta aberto.
void home_end(void) { }
void home_register_ret(int idx_, double posSec, double durSec) {
  int new_one = -1;
  if (idx_ >= 0 && durSec > 1.0) {
    double p = posSec / durSec;
    if (p >= 0.01 && p < 0.90) new_one = idx_;
  }
  if (new_one != resumeIndex) { resumeIndex = new_one; resumeRev++; }
  else if (new_one >= 0) resumeRev++; // atualiza barra/tempo da mesma sessao
  const CatItem *c = new_one >= 0 ? cat_item_exact(new_one) : NULL;
  snprintf(resumeId, sizeof resumeId, "%s", c ? c->imdb : "");
}
// "Dismiss from Resume" in the poster menu: only the Resume row goes away; the
// title keeps its progress and stays in Continue watching.
void home_dismiss_ret(void) {
  if (resumeIndex < 0 && !resumeId[0]) return;
  resumeIndex = -1; resumeId[0] = 0; resumeRev++;
}
int home_wants_quit(void) { return quit; }

void home_cancel_interaction(void) {
  okSince = 0;
  okPressing = 0;
  okLongFired = 0;
  okConsumeRelease = 0;
  okHold = 0.0f;
  requestOpen = requestPlay = requestMenu = 0;
  requestSocial = requestPersonSocial = requestGuide = 0;
  guideId[0] = 0;
}

int home_item_focused(HomeItem *out) {
  if (!hasItemFocus) return 0;
  *out = itemFocus;
  return 1;
}

int home_n_arts(void) { return nBd; }
// Quando ha catalogo, a arte vem dele (na ordem certa, casada com o titulo);
// sem catalogo, cai na varredura da pasta.
const char *home_backdrop(int i) {
  const CatItem *c = cat_item_exact(i);
  return c && c->backdrop[0] ? c->backdrop : NULL;
}
// Last landscape art the hero actually drew (Settings blurs it behind itself).
const char *home_art_hero(void) { return artHeroView; }
const char *home_art(int i) { return (nBd && i >= 0 && i < nBd) ? bd[i] : NULL; }

// Consome o pedido de abrir: quem le, zera. Assim o OK vale uma vez so, mesmo
// que o quadro demore.
int home_asked_open(void) { int v = requestOpen; requestOpen = 0; return v; }
int home_asked_play(void) { int v = requestPlay; requestPlay = 0; return v; }

// The spotlight title to resume, when the focus is on the spotlight: same test
// as its "Resume" button (contHero / followHero in the hero drawing). -1 = none.
int home_hero_resumed(void) {
  const CatItem *ci;
  if (!focusHero || !settings_hero_on()) return -1;
  ci = cat_item_exact(heroCurrent);
  if (!ci) return -1;
  if ((ci->progress > 0 && ci->remainingMin > 0) || (ci->posSec > 0 && ci->remainingMin <= 0) ||
      (ci->progress == 0 && (trakt_e_a_follow(ci->imdb) || simkl_e_a_follow(ci->imdb))))
    return heroCurrent;
  return -1;
}

// Consome o pedido de abrir o menu lateral: quem le, zera.
int home_asked_menu(void) { int v = requestMenu; requestMenu = 0; return v; }
