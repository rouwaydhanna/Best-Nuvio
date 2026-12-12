#include "sub_pref.h"
#include "sub_memo.h"
#include "queue.h"
#include "restriction.h"
#include "watch_service.h"
#include "trakt_watched.h"
// Roteador de telas.
//
// Antes disto o main.c decidia entre home e detalhe com um if. Com menu, busca,
// biblioteca, ajustes e player, esse if viraria um emaranhado onde cada tela
// precisa saber das outras — e a regra de "quem come a tecla" ficaria espalhada
// por seis arquivos. Aqui existe uma tela CORRENTE e uma unica ordem de
// prioridade, escrita num lugar so.
//
// Ordem de quem recebe o D-pad, de cima para baixo:
//   1. player  — cobre a tela inteira
//   2. detalhe — camada sobre a tela corrente
//   3. menu    — camada sobre a tela corrente
//   4. a tela corrente (home, busca, biblioteca ou ajustes)
#include "pointer.h"
#include "app.h"
#include "crash.h"
#include "log.h"
#include "addons_ui.h"
#include "login.h"
#include "session.h"
#include "profiles.h"
#include "profile_picker.h"
#include "sync.h"
#include "trakt_auth.h"
#include "simkl_auth.h"
#include "simkl.h"
#include "lists.h"
#include "text.h"
#include "tex_cache.h"
#include "hero_art.h"
#include "art_choice.h"
#include "see_all.h"
#include "guide.h"
#include "guide_reminder.h"   /* aviso do lembrete de programa do guia */
#include "epg.h"
#include "posplay.h"
#include "ctxmenu.h"
#include "milestone.h"
#include <string.h>
#include "home.h"
#include "trailer.h"
#include "screensaver.h"
#include "detail.h"
#include "menu.h"
#include "search.h"
#include "discover.h"
#include "showcase.h"
#include "library.h"
#include "explore.h"
#include "schedule_ui.h"
#include "schedule.h"
#include "arrival.h"
#include "schedule_notice.h"
#include "profile.h"
#include "saved.h"
#include "recommend.h"
#include "rec_send.h"
#include "saved_panel.h"
#include "saved_intro.h"
#include "whatsnew.h"
#include "whatsnew11.h"
#include "whatsnew12.h"
#include "whatsnew13.h"
#include "whatsnew131.h"
#include "whatsnew132.h"
#include "whatsnew133.h"
#include "whatsnew134.h"
#include "whatsnew139.h"
#include "whatsnew1312.h"
#include "whatsnew142.h"
#include "whatsnew148.h"
#include "telemetry.h"
#include "notices.h"
#include "rec_intro.h"
#include "update.h"
#include "pip_intro.h"
#include "social.h"
#include "settings.h"
#include "anim.h"
#include "diagnostics.h"
#include "debrid.h"
#include "player.h"
#include "streams.h"
#include "plugins.h"
#include "stalker.h"
#include "xtream.h"
#include "source_pref.h"
#include "video.h"
#include "addons.h"
#include "lang.h"
#include "discovery.h"
#include "series_alias.h"
#include "next.h"
#include "source_cache.h"
#include "trakt.h"
#include "progress.h"
#include "sync_progress.h"
extern int trakt_watched_kind(const char *imdb, const char *kind, int mark);
#include "watched.h"
#include "tracks.h"
#include "episodes.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

// Link de debrid expira em minutos; um minuto e folga suficiente para o usuario
// apertar Reproduzir logo depois de abrir o titulo sem pagar uma busca a mais.
#define NV_LINK_VALID_MS 60000
// Uma URL pode responder bem a sonda e ainda assim travar quando o player
// abre o conteudo real. Filme nao passa pelo watchdog de canal, entao sem este
// prazo a tela fica em "carregando" para sempre e a pessoa precisa abrir a
// folha para escolher outra fonte na mao.
#define VOD_SOURCE_DEADLINE_MS 30000
#define VOD_SOURCE_BUFFER_MS 30000
// QUANTAS FONTES O AUTOMATICO ENTREGA AO PLAYER NUMA REPRODUCAO: a primeira
// mais as de "Outra fonte se falhar" em Ajustes. Ate a 1.4.3 eram 8 fixas, e
// cada uma e um arquivo a mais na conta de debrid (issue #130).
#define VOD_SOURCE_MAX_ATTEMPTS (1 + settings_source_refill())

// Watch queue hand-over (queue.c): the title to open next and whether binge
// mode should press play once its page is open.
static char queueOpen[32];
static int  queuePlay;

// PORTA DE TESTE: "abrir:tt0121955" em /tmp/nuvio-key (main.c) abre o titulo
// pelo mesmo caminho de uma recomendacao ou aviso — sem navegar ate ele por
// setas. Chegar em South Park pela busca com o teclado da tela sao dezenas de
// teclas; aqui e uma linha.
static char openTest[64];
void app_open_title(const char *imdb) {
  snprintf(openTest, sizeof openTest, "%s", imdb ? imdb : "");
}

static int waitingSource;
static Screen_ profileBackScreen;
static int profileSwapByBar;
// Episodio que o card de "Continuar assistindo" ANUNCIAVA quando o OK pediu
// para tocar (issue #93). Armado no ramo home_asked_play e consumido pelo
// ramo de detail_asked_play, no lugar do episodeTarget — que neste
// instante ainda nao tem a lista de episodios nem o "proximo" que
// resume_draw calculou para desenhar o card.
static int cwPlayT, cwPlayE;
static pthread_t threadSource;
static int threadSourceLive;                  // 0 = canal escolheu sem o fio
static _Atomic int sourceChosen = -2;   // release/acquire entre verificacao e UI
// O create_link do Stalker bloqueia a rede. O pedido leva uma copia do id;
// nenhum fio de rede le player_id_channel(), que pode mudar durante um zap.
static _Atomic unsigned stalkerGen;
enum { FJOB_IDLE, FJOB_RUNNING, FJOB_DONE };
enum { FJOB_NONE, FJOB_ADDON, FJOB_CHANNEL, FJOB_STALKER };
typedef struct {
  _Atomic int state;
  int kind;
  int renewing;
  int result;
  Uint32 deadline;
  unsigned gen;
  char id[80];
  char url[4096];
} SourceJob;
static SourceJob sourceJob;
static unsigned sourceRequestGen;
static int sourcePendingKind;
static int sourcePendingRenewing;
static unsigned sourcePendingGen;
static char sourcePendingId[80];
static int stalkerRenewing;

// WATCHDOG DE CANAL. A verificacao por fonte (stream_first_good) custa ate
// ~20 s com candidatas mortas — medido no log: 4 delas estouraram o timeout e
// o canal abriu depois de 19 s de "carregando". Para TV ao vivo a lista do
// addon ja vem curada (FrostView manda FHD/HD/SD na ordem), entao o canal vai
// DIRETO para a primeira fonte e este par vigia: nao abriu em ~12 s ou o
// player marcou erro, tenta a proxima da lista sem pedir nada ao dono.
// A folha foi aberta com um player ESPERANDO fonte (settings_source_manual).
// Serve para uma pergunta so: se ela fechar sem escolha, quem avisa o player?
// Sem isto, sair da folha com Voltar deixaria a tela em "carregando" para
// sempre — o pedido de fonte ja tinha sido consumido e ninguem mais viria.
static int    sheetToPlay;
// Quantas renovacoes de link seguidas um canal de portal ganha antes de virar
// erro. Tres: um link que expirou renova na primeira; um portal fora do ar
// falha nas tres e para de tentar em ~36 s em vez de nunca.
#define CHANNEL_STALKER_ATTEMPTS 3
static int    stalkerAttempts;
static int    channelSourceIdx = -1;         // indice na lista de streams, -1 = fora
static Uint32 channelSourceSince;            // quando a fonte atual foi pedida
// So o automatico usa o fallback. Uma escolha manual e uma decisao explicita
// do dono e nao pode ser trocada por outra fonte por tras da tela.
static int    sourceVODAuto;
static int    sourceVODAttempts;
static Uint32 sourceVODSince;
static void clearSourceVOD(void);
#define CHANNEL_SOURCE_DEADLINE_MS 12000
// PRAZO CURTO para fonte que JA PROVOU estar ruim. A conferencia de playlist
// (stream_channel_first_live) classifica cada candidata antes de tocar; quando
// a escolhida e apenas "muda" — nao devolveu a playlist em 3 s — dar a ela os
// mesmos 12 s de uma fonte sadia e somar espera sobre espera. MEDIDO na LG num
// canal fora do ar: 3 s de conferencia + 12 s de watchdog POR FONTE.
// Os 12 s continuam valendo para a fonte VIVA, que e onde eles existem para
// servir: um canal 4K pesado legitimamente demora isso para abrir.
#define CHANNEL_SOURCE_DEADLINE_CHANGES_MS 4000
// TRAVA DEPOIS DE ABRIR. Um canal ao vivo com 12 s de imagem congelada ja
// perdeu — ao contrario de um filme, nao ha nada para recuperar esperando: o
// que passou, passou. O numero e o mesmo do prazo de abertura de proposito, e
// pelo mesmo motivo de escala: um pico de rede que enche o buffer de novo
// termina MUITO antes disso, entao o que sobrevive a 12 s nao e pico, e fonte
// morta. Baixar mais arrisca trocar de fonte num engasgo que ia passar.
#define CHANNEL_LOCK_MS 12000
#define CHANNEL_OPENS_CEILING_MS 45000   // com buffer cheio e sem quadro; ver o watchdog

static ProfileData profilePending;
static int profileSuccess;
static _Atomic int profileLoad; // 0=ocioso, 1=rede, 2=snapshot pronto
static _Atomic unsigned profileGen = 1;
static pthread_mutex_t profileLock = PTHREAD_MUTEX_INITIALIZER;
typedef struct { unsigned gen; int profile; char account[96]; } ProfileRequest;
static void *loadProfile(void *u) {
  ProfileRequest *request=u;
  ProfileData new_one={0};
  int success=trakt_profile(&new_one);
  pthread_mutex_lock(&profileLock);
  // A troca de conta/perfil invalida a resposta. O worker termina, mas nunca
  // publica uma identidade antiga nem deixa um snapshot obsoleto na fila.
  if(request->gen==atomic_load_explicit(&profileGen,memory_order_acquire) &&
     atomic_load_explicit(&profileLoad,memory_order_relaxed)==1 && session_logged_in() &&
     profiles_active()==request->profile && !strcmp(session_user(),request->account)){
    profileSuccess=success;
    profilePending=new_one;
    atomic_store_explicit(&profileLoad,2,memory_order_release);
  }
  pthread_mutex_unlock(&profileLock);
  free(request);
  return NULL;
}
static void invalidateProfile(void) {
  atomic_fetch_add_explicit(&profileGen,1,memory_order_acq_rel);
  atomic_store_explicit(&profileLoad,0,memory_order_release);
  pthread_mutex_lock(&profileLock);memset(&profilePending,0,sizeof profilePending);profileSuccess=0;pthread_mutex_unlock(&profileLock);
  profile_set_data(NULL);
}
static void requestProfile(void) {
  pthread_t t;
  int expected = 0;
  ProfileRequest *request;
  profile_set_loading(1);
  if (!atomic_compare_exchange_strong(&profileLoad, &expected, 1)) return;
  request=calloc(1,sizeof *request);
  if(!request){atomic_store(&profileLoad,0);profile_set_error("Could not start the search. Try again.");return;}
  request->gen=atomic_load_explicit(&profileGen,memory_order_acquire);
  request->profile=profiles_active();
  snprintf(request->account,sizeof request->account,"%s",session_user());
  if (pthread_create(&t, NULL, loadProfile, request) == 0) pthread_detach(t);
  else { free(request); atomic_store(&profileLoad,0); profile_set_error("Could not start the search. Try again."); }
}

// A verificacao faz uma requisicao por fonte candidata e bloqueia; num fio
// proprio a tela segue em 60fps mostrando "Abrindo fonte".
static void *chooseSource(void *u) {
  SourceJob *job = u;
  // Ate 8: numa lista tipica de 12, as primeiras costumam ser do mesmo
  // provedor e falham juntas quando o arquivo nao esta em cache. Testar poucas
  // devolvia "nenhuma fonte serve" com fontes boas logo adiante. Sao 8 NO
  // MAXIMO e uma por vez, parando na primeira que serve; com "Primeira da
  // lista" streams.c reduz para 1 (issue #130).
  job->result = stream_first_good(8);
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
// O MESMO PARA CANAL, fora do fio de desenho. stream_channel_first_live
// cria os fios da sonda e os JOINTA — e era chamada direto do laco de
// desenho: cada canal aberto no guia custava ate CHANNEL_DEADLINE_S (3 s) de tela
// parada, medido na C9 do dono (21/09/2026: `upd=3012` em todo canal, "o
// guia fica travando"). O prazo do watchdog e decidido aqui tambem, com a
// classe da escolhida, e lido pelo laco quando sourceChosen deixa de ser -2.
static Uint32 channelSourceDeadline;
static void *chooseSourceChannel(void *u) {
  SourceJob *job = u;
  int e;
  e = stream_channel_first_live(8);
  job->deadline = (e >= 0 && !stream_channel_deadline_long(e))
                  ? CHANNEL_SOURCE_DEADLINE_CHANGES_MS : CHANNEL_SOURCE_DEADLINE_MS;
  // -1 so acontece quando TODAS responderam dizendo que nao tem segmento.
  // Ai nao ha o que tentar, mas a primeira da lista com o watchdog ainda e
  // melhor que uma tela de erro sem nenhuma tentativa.
  if (e < 0) e = stream_auto();
  job->result = e;
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
static void *chooseSourceStalker(void *u) {
  SourceJob *job = u;
  char url[4096];
  int ok = stalker_resolve(job->id, url, sizeof url);
  // O worker publica somente no seu job. O consumidor confere a geracao e o
  // id depois do acquire; nenhuma resposta velha toca o mailbox da sessao
  // corrente.
  snprintf(job->url, sizeof job->url, "%s", ok ? url : "");
  job->result = ok ? 0 : -1;
  atomic_store_explicit(&job->state, FJOB_DONE, memory_order_release);
  return NULL;
}
static unsigned newGenSource(void) {
  return atomic_fetch_add_explicit(&stalkerGen, 1, memory_order_acq_rel) + 1;
}
static void clearSourcePending(void) {
  sourcePendingKind = FJOB_NONE;
  sourcePendingRenewing = 0;
  sourcePendingGen = 0;
  sourcePendingId[0] = 0;
}
static void clearSourceVOD(void) {
  sourceVODAuto = 0;
  sourceVODAttempts = 0;
  sourceVODSince = 0;
}
static int startSourceJob(int kind, unsigned gen, const char *id, int renewing) {
  SourceJob *job = &sourceJob;
  if (threadSourceLive || atomic_load_explicit(&job->state, memory_order_acquire) != FJOB_IDLE)
    return 1; // single-flight: o chamador agenda e o polling inicia depois
  job->kind = FJOB_NONE;
  job->renewing = 0;
  job->result = -1;
  job->deadline = 0;
  job->gen = 0;
  job->id[0] = 0;
  job->url[0] = 0;
  job->kind = kind;
  job->renewing = renewing;
  job->gen = gen;
  if (id) snprintf(job->id, sizeof job->id, "%s", id);
  atomic_store_explicit(&job->state, FJOB_RUNNING, memory_order_release);
  if (pthread_create(&threadSource, NULL,
                     kind == FJOB_STALKER ? chooseSourceStalker :
                     kind == FJOB_CHANNEL ? chooseSourceChannel : chooseSource,
                     job) != 0) {
    atomic_store_explicit(&job->state, FJOB_IDLE, memory_order_release);
    return -1;
  }
  threadSourceLive = 1;
  return 0;
}
static int requestSourceJob(int kind, unsigned gen, const char *id, int renewing) {
  int r = startSourceJob(kind, gen, id, renewing);
  if (r == 1) {
    sourcePendingKind = kind;
    sourcePendingRenewing = renewing;
    sourcePendingGen = gen;
    snprintf(sourcePendingId, sizeof sourcePendingId, "%s", id ? id : "");
    return 1;
  }
  if (r < 0) return -1;
  return 0;
}
#include "catalog.h"
#include "gfx.h"
#include "catalog.h"
#include "layout.h"
#include <stdio.h>

static Screen_ screen = SCREEN_HOME;
static int quit = 0;
static int leftByUp;       // CIMA no limite superior entrega foco ao menu
// A barra e uma camada de navegacao, mas nao pode disputar o Guia de TV nem
// um canal minimizado. Manter a regra aqui evita que cada tela invente sua
// propria nocao de PiP/Guia.
static int sidebar_allowed(void) {
  return screen != SCREEN_GUIDE && !player_mini_active();
}
// profiles_active() no instante em que a tela de escolha abriu. So serve para uma
// pergunta: a pessoa TROCOU de perfil, ou confirmou o mesmo? Agora que a tela
// aparece a cada arranque, confirmar o mesmo perfil e o caso comum — e recarga
// (invalidar o Trakt, reaplicar ajustes, um ciclo de sync inteiro de ~8
// requisicoes) num perfil que nao mudou seria pagar o preco da troca em toda
// abertura do app.
static int profileBefore = 1;
// A escolha termina primeiro; a Home so fica visivel depois que a retomada
// deste perfil passou pelo addon de metadados (ou pelo prazo de rede).
static int enteringProfile;
static Uint32 enteringProfileEm;

// O detalhe precisa do retangulo REAL de onde o card saiu para o voo comecar
// dali. Cada tela que abre um titulo entrega o seu; quando nenhuma entrega
// (caso do menu ou de um indice vindo de fora), cai para a tela inteira.
static void openTitle(const HomeItem *it) {
  const CatItem *c;
  if (!it || !it->art_img) return;
  c = cat_item(it->idx_);
  if (c) {
    CatItem edit = *c;
    if (series_alias_apply(&edit)) {
      cat_update_item(it->idx_, &edit);
      c = cat_item(it->idx_);
    }
  }
  // ITEM COM ID "tmdb:<n>" — resultado de busca de um addon do TMDB (o dono,
  // 20/09/2026: "tem titulos da busca que quando abre nao vem com as artes e
  // informacoes nenhuma"). O detalhe pede tudo ao Cinemeta por imdb, e
  // /meta/series/tmdb:456.json responde 404: sem temporadas, sem episodios,
  // addons sem fonte. A resolucao pelo TMDB/Cinemeta continua em segundo
  // plano, mas o detalhe abre ja com a arte do resultado. Se essa consulta
  // falhar, o OK ainda precisa mostrar o titulo escolhido.
  if (c && !c->imdbSource[0] &&
      (!strncmp(c->imdb, "tmdb:", 5) ||
       (strncmp(c->imdb, "tt", 2) && c->tmdb > 0)) && desc_key_tmdb() &&
      desc_key_tmdb()[0] && !desc_title_fetching()) {
    desc_request_title_tmdb(c->tmdb > 0 ? c->tmdb : atol(c->imdb + 5),
                           !strcmp(c->kind, "series") ? "tv" : "movie");
  }
  detail_open(it);
}

static void openByIndex(int i) {
  const CatItem *c = cat_item(i);
  if (!c || (!c->backdrop[0] && !c->poster[0])) return;
  HomeItem it;
  GfxRect all = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // O `it` e da PILHA e esta funcao preenchia todos os campos MENOS o indice —
  // que ia como lixo. Como a biblioteca e a busca abrem por aqui, qualquer
  // titulo escolhido nelas levava ao mesmo filme. A home nao sofria porque ela
  // entrega o HomeItem inteiro, ja com o indice.
  //
  // O campo existe exatamente por causa deste defeito, e o comentario dele em
  // home.h ja avisava: "faltava, e por isso o detalhe abria sempre o item 0".
  // Zerar a struct antes garante que o proximo campo novo nasca definido em vez
  // de repetir a historia.
  memset(&it, 0, sizeof it);
  it.idx_ = i;
  it.rect = all;
  it.art_img = c->backdrop[0] ? c->backdrop : c->poster;
  it.title_text = c->title_text;
  it.genre_name = c->genre_name;
  it.meta = c->meta;
  openTitle(&it);
}

// Monta o id que os addons esperam. Para serie e "tt1234567:temporada:episodio";
// sem os dois numeros a resposta volta VAZIA com HTTP 200, e era por isso que o
// addons_fetch cravava ":1:1" — o que fazia toda a serie mostrar as fontes do
// episodio 1, qualquer que fosse o escolhido.
static void idOfTarget(const CatItem *ci, char *dst, size_t n) {
  int t = 0, e = 0;
  const char *id;
  if (!ci) { if (n) dst[0] = 0; return; }
  id = cat_id_source(ci);
  if (!strcmp(ci->kind, "series")) {
    if (!detail_ep_focus(&t, &e) || t < 1 || e < 1) {
      t = ci->seasonSource > 0 ? ci->seasonSource :
          ci->season > 0 ? ci->season : 1;
      e = ci->episode2 > 0 ? ci->episode2 : 1;
    }
    if (ci->imdbSource[0] && t == 1) {
      int arc = series_alias_monster_season(ci->title_text);
      if (arc > 0) t = arc;
    }
    snprintf(dst, n, "%s:%d:%d", id, t, e);
  }
  else
    snprintf(dst, n, "%s", id);
}

// A tela de Diagnostico foi aberta pelo cartao da 1.4.2, nao por Ajustes.
static int diagDaHome;

// SCREEN CROSSFADE (Netflix-style). Switching between the top-level screens
// (Home, Search, Explore, Library, Schedule, Settings...) used to be a hard
// cut, and the new screen then filled in over several frames: text is
// rasterized at most TXT_BY_FRAME lines per frame (text.c), so the Search
// keyboard visibly built itself row by row. Now the old screen is captured once
// into the snapshot FBO and fades out over the new one in NV_SWAP_MS, which
// also hides that trickle. Cost: one extra render of the old screen on the
// first frame, then one full-screen textured quad while the fade runs.
// swapPhase: 0 = idle, 1 = capture the old screen on the next draw, 2 = fading.
#define NV_SWAP_MS 260.0f
static Screen_ swapOf;
static int swapPhase;
static Uint32 swapEm;
static float swapT;

static void swapScreen(Screen_ new2) {
  if (new2 == screen) return;
  // Only between screens that actually draw something under the bar: login
  // and profile pick have their own entrances.
  swapPhase = 0;
  if (!anim_policy_reduced && gfx_snap_ok() &&
      screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE &&
      new2 != SCREEN_LOGIN && new2 != SCREEN_CHOICE_PROFILE) {
    swapOf = screen;
    swapPhase = 1;
  }
  screen = new2;
  // Cada tela zera o proprio estado ao ser aberta: voltar para a busca com o
  // texto de duas navegacoes atras seria lixo, nao memoria util.
  switch (screen) {
    case SCREEN_EXPLORE:   explore_start();   break;
    case SCREEN_GUIDE:       guide_open();         break;
    case SCREEN_SEARCH:      search_start();      break;
    case SCREEN_DISCOVER: showcase_start(); break;
    case SCREEN_LIBRARY: library_start(); break;
    case SCREEN_SCHEDULE:     schedule_ui_start();   break;
    case SCREEN_PROFILE:     profile_open(); requestProfile(); break;
    case SCREEN_SETTINGS:    settings_start();    break;
    case SCREEN_DIAGNOSTICS: diagnostics_start(); break;
    default: break;
  }
}

// The episode a Continue watching card / the spotlight's Resume plays: the
// card's own, or the NEXT one when the card's has finished (next_to_item).
// Shared by the play request and the spotlight's source prefetch, so both
// name the same id.
static void episodeDaResumed(int idx_, int *t, int *e) {
  const CatItem *cw = cat_item(idx_);
  NextSuggestion next;
  *t = *e = 0;
  if (!cw || strcmp(cw->kind, "series")) return;
  *t = cw->season; *e = cw->episode2;
  if (cw->imdbSource[0] && *t == 1) {
    int arc = series_alias_monster_season(cw->title_text);
    if (arc > 0) *t = arc;
  }
  if (next_to_item(cw, cat_episode(idx_, 0), cat_n_episodes(idx_),
                     (long long)time(NULL) * 1000LL, &next)) {
    *t = next.season; *e = next.episode2;
  }
}

static void targetPlayer(char *target, size_t size) {
  const CatItem *c = cat_item(player_index());
  const char *id;
  int t, e;
  player_episode_current(&t, &e);
  // Canal no ar: o id congelado na abertura vence o indice, que uma
  // republicacao do catalogo ja pode ter apontado para outro item.
  if (player_id_channel()[0]) { snprintf(target,size,"%s",player_id_channel()); return; }
  if (!c) { target[0] = 0; return; }
  id = cat_id_source(c);
  if (t > 0 && e > 0) snprintf(target,size,"%s:%d:%d",id,t,e);
  else snprintf(target,size,"%s",id);
}
static void fetchToPlayer(void) {
  char target[64]; targetPlayer(target,sizeof target);
  const char *idC = player_id_channel();
  // Episodio novo abre um ciclo novo de fontes. A fonte automatica do
  // episodio anterior nao pode contaminar o watchdog nem a lista de exclusao.
  clearSourceVOD();
  // CARIMBA O ALVO ANTES DE PEDIR (issue #101). A lista que voltar passa a
  // saber de que episodio ela e; sem isto ninguem consegue distinguir "a lista
  // do E6" de "a lista do E5 que ninguem invalidou". Ver streams.h.
  stream_set_target(target);
  if (idC[0]) { addons_fetch(target,"tv"); addons_fetch_subtitles(target,"tv"); return; }
  {
    const CatItem *c = cat_item(player_index());
    if (c && target[0]) {
      addons_fetch(target,c->kind);
      addons_fetch_subtitles(target,c->kind);
    }
  }
}
// ID BASE DO TITULO EM JOGO, sem ":temporada:episodio".
//
// E a chave da preferencia de fonte, e ela e DO TITULO de proposito: o issue
// #56 pede que o episodio seguinte continue na fonte do anterior, entao um
// registro por episodio nao serviria para nada — ele so existiria depois de a
// pessoa ja ter escolhido naquele episodio.
//
// Canal ao vivo nao tem preferencia: a lista dele e outra a cada zapeada, o
// "provedor" e o mesmo para todos os canais do addon, e ali quem manda e o
// watchdog de fonte morta. Devolve vazio, e vazio desliga tudo isto.
static void idBaseOfTitle(char *dst, size_t size) {
  const CatItem *c;
  if (size) dst[0] = 0;
  if (player_id_channel()[0]) return;
  c = cat_item(player_is_open() ? player_index() : detail_index());
  if (!c || !c->imdb[0]) return;
  source_pref_id_base(cat_id_source(c), dst, (unsigned)size);
}

static void openSourcesOfTitle(void) {
  int idx=player_is_open()?player_index():detail_index();
  const CatItem *item=cat_item(idx);
  int t=0,e=0;
  char line[240]="";
  stream_sheet_identity(item);
  if(player_is_open()) {
    stream_sheet_context(player_line_episode());
  } else if(item && !strcmp(item->kind,"series") && detail_ep_focus(&t,&e) && t>0 && e>0) {
    snprintf(line,sizeof line,"T%d E%d",t,e);
    for(int i=0;i<cat_n_episodes(idx);i++) {
      const CatEp *ep=cat_episode(idx,i);
      if(ep && ep->season==t && ep->episode2==e && ep->name_str[0]) {
        snprintf(line,sizeof line,"T%d E%d · %s",t,e,ep->name_str);
        break;
      }
    }
    stream_sheet_context(line);
  } else stream_sheet_context("");
  stream_sheet_open();
}

static void episodeOfDetail(void) {
  int t=0,e=0;
  detail_ep_focus(&t,&e);
  player_set_episode(t,e);
}

// Canal de portal Stalker: a fonte NAO vem de addon, e o link e de uso unico.
//
// Cada reproducao pede um `create_link` novo. Guardar a URL seria o unico erro
// que este caminho nao perdoa: ela vale minutos, e o que sobrevive a pausa, ao
// zap e a reabertura do app e o `cmd`, que mora em stalker.c.
//
// Bloqueia ~200-600 ms na TV, no fio de desenho. E o mesmo custo que o ramo de
// addon ao lado ja paga: stream_channel_first_live cria fios e os JOINTA
// aqui, gastando ate meio segundo por fonte morta. Uma requisicao e menos que
// isso, e o canal nao abre sem ela de qualquer jeito.
static int buildChannelStalker(const char *id, const char *url) {
  Stream s;
  if (!id || !id[0] || !url || !url[0]) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.label2, sizeof s.label2, "%s", "IPTV portal");
  snprintf(s.provider, sizeof s.provider, "%s", "stalker");
  s.fileIdx = -1;
  stream_set_list(&s, 1);
  return 0;
}

// Canal Xtream: a URL e estavel e nasce do cadastro (ver xtream.h). Nao vai a
// rede; e o mesmo formato de lista de UMA fonte do portal Stalker.
static int resolveChannelXtream(void) {
  Stream s;
  char url[4096];
  if (!xtream_url(player_id_channel(), url, sizeof url)) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.label2, sizeof s.label2, "%s", "Xtream");
  snprintf(s.provider, sizeof s.provider, "%s", "xtream");
  s.fileIdx = -1;
  stream_set_list(&s, 1);
  return 0;
}

// Um unico worker pode existir. O fio de desenho so junta depois de DONE;
// enquanto RUNNING, uma troca invalida por geracao e agenda o pedido seguinte.
// Assim Xtream (sincrono) nao espera Stalker e addon nao reutiliza o handle.
static void processSourceJob(void) {
  SourceJob *job = &sourceJob;
  int kind, renewing, result, state, sameId = 1;
  Uint32 deadline;
  unsigned gen;
  char id[80], url[4096];
  int apply;
  if (!threadSourceLive ||
      atomic_load_explicit(&job->state, memory_order_acquire) != FJOB_DONE)
    return;
  pthread_join(threadSource, NULL);
  threadSourceLive = 0;
  state = atomic_load_explicit(&job->state, memory_order_relaxed);
  (void)state;
  kind = job->kind; renewing = job->renewing; result = job->result;
  deadline = job->deadline; gen = job->gen;
  snprintf(id, sizeof id, "%s", job->id);
  snprintf(url, sizeof url, "%s", job->url);
  atomic_store_explicit(&job->state, FJOB_IDLE, memory_order_release);
  apply = gen == sourceRequestGen &&
            gen == atomic_load_explicit(&stalkerGen, memory_order_acquire);
  if (kind == FJOB_STALKER) {
    const char *idCurrent = player_id_channel();
    sameId = idCurrent[0] && !strcmp(id, idCurrent);
    if (renewing) {
      int session = (player_is_open() || player_mini_active()) && !player_wants_quit();
      if (apply && sameId && session && result == 0 && url[0] &&
          buildChannelStalker(id, url) == 0) {
        const Stream *s = stream_item(0);
        stalkerRenewing = 0;
        stalkerAttempts++;
        stream_set_current(0);
        channelSourceIdx = 0;
        channelSourceSince = SDL_GetTicks();
        if (s) player_set_source(s->url);
        milestone("canal: link renovado");
      } else if (apply && sameId) {
        stalkerRenewing = 0;
        channelSourceIdx = -1;
        if (session) {
          if (player_mini_active()) player_close_mini();
          else player_error_source();
        }
      }
      apply = 0; // renovacao ja foi aplicada aqui, nunca no bloco generico
    } else if (apply && sameId &&
               (player_is_open() || player_mini_active()) && !player_wants_quit() &&
               result == 0 && url[0] &&
               buildChannelStalker(id, url) == 0) {
      sourceChosen = 0;
      channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
    } else if (apply) {
      sourceChosen = -1;
    }
  } else if (apply) {
    sourceChosen = result;
    if (kind == FJOB_CHANNEL) channelSourceDeadline = deadline;
  }
  // O job antigo foi recolhido. Só agora o slot pode receber o pedido que
  // ficou pendente durante a troca; uma geracao nova torna o pendente obsoleto.
  if (sourcePendingKind &&
      (sourcePendingRenewing || waitingSource == 2) &&
      sourcePendingGen == sourceRequestGen &&
      sourcePendingGen == atomic_load_explicit(&stalkerGen, memory_order_acquire)) {
    int pKind = sourcePendingKind, pRenewing = sourcePendingRenewing;
    unsigned pGen = sourcePendingGen;
    char pId[80];
    snprintf(pId, sizeof pId, "%s", sourcePendingId);
    clearSourcePending();
    if (startSourceJob(pKind, pGen, pId, pRenewing) < 0) {
      if (pRenewing) stalkerRenewing = 0;
      else sourceChosen = -1;
    }
  }
}
static void cancelSourceIfLeft(void) {
  int jobStalker = (threadSourceLive && sourceJob.kind == FJOB_STALKER) ||
                   sourcePendingKind == FJOB_STALKER;
  if (jobStalker &&
      (player_wants_quit() || (!player_is_open() && !player_mini_active()))) {
    newGenSource();
    stalkerRenewing = 0;
    sourceChosen = -1;
    channelSourceIdx = -1;
    clearSourcePending();
  }
}

// NENHUMA FONTE, COM A CAUSA NO CARTAO (issue #112). Antes daqui saia sempre
// o cartao generico: "Nao foi possivel abrir a fonte / Abra Fontes para
// escolher outra opcao" — num canal cuja lista veio vazia, nada foi aberto e
// a folha de Fontes estaria vazia, entao as duas frases mandavam a pessoa a
// um lugar sem saida. No registro 1647 (Samsung) foram oito canais assim e o
// relato foi "tela preta". A causa ja existia para a folha de fontes
// (addons_reason_empty); aqui ela vira o titulo do cartao. Sem causa
// conhecida (lista do cache, ou houve fonte e nenhuma serviu) o canal ainda
// ganha uma frase de canal, e o filme fica com a generica.
static void errorNoSource(void) {
  char reason[160];
  int channel = player_id_channel()[0] != 0;
  int noPlan = debrid_no_plan();
  // CONTA DE DEBRID SEM PLANO vem antes de tudo: e a causa que a pessoa pode
  // resolver, e "nenhuma fonte serve" sozinho a mandava procurar outra fonte
  // do mesmo servico (registros 1731-1774). O aviso fica marcado como dado.
  if (noPlan && !channel) {
    (void)debrid_no_plan_new();
    player_error_source_reason(i18n(debrid_no_plan_phrase(noPlan)),
        i18n("Open Sources to pick a direct source."));
  } else if (!channel && debrid_outside_of_cache() > 0) {
    // NENHUMA SERVIU E HAVIA TORRENT FORA DE CACHE (o "P2P" do TorBox). O
    // automatico nao manda baixar — so toca o que esta pronto —, mas a folha
    // manda. Sem esta frase a pessoa lia "nenhuma fonte" numa lista cheia.
    player_error_source_reason(i18n("The torrent sources in this list aren't cached on your debrid service"),
        i18n("Open Sources and pick one: the service starts downloading it."));
  } else if (addons_reason_empty(reason, sizeof reason))
    player_error_source_reason(reason, channel
        ? i18n("Pick another channel in the guide or try again later.")
        : i18n("Open Sources to pick another option or reload."));
  else if (channel)
    player_error_source_reason(i18n("No source for this channel opened right now"),
        i18n("Pick another channel in the guide or try again later."));
  else player_error_source();
}

// TORRENT SEM URL ESCOLHIDO A DEDO — o "P2P" do TorBox.
//
// A folha entregava a escolha a player_set_source(s->url), e num torrent
// que so tem infoHash a url e VAZIA: player_set_source volta calado e o
// player fica em "carregando" para sempre. Registros 1739 (1.4.1) e 2325
// (1.4.3): "fonte escolhida: Torrentio 1080p" e nenhum "[video] URL" depois.
// So o automatico passava pelo debrid — e o automatico, de proposito, so toca
// o que esta em cache. Um torrent fora de cache no TorBox, portanto, nao
// tocava por caminho nenhum.
//
// Aqui a escolha vai a debrid_resolve_chosen NUM FIO PROPRIO (a rede do
// debrid leva segundos, e a TV nao pode parar de desenhar), que manda o
// servico baixar o que nao tem. Terminado: toca. Ainda baixando: o cartao
// diz quem baixa e quanto falta, em vez da tela parada.
//
// UM FIO POR VEZ, como o de fonte. Uma escolha nova com um em curso fica
// PENDENTE e sai quando o anterior termina; `torrentSession` sobe a cada
// escolha, e a resposta que chega de uma escolha velha e descartada.
typedef struct {
  _Atomic int state;           // 0 livre, 1 rodando, 2 pronto
  int idx_, result, pct;
  unsigned genList, session;
  char url[4096], service[32];
} TorrentJob;
static TorrentJob torrentJob;
static pthread_t threadTorrent;
static int threadTorrentLive;
static unsigned torrentSession;
static int torrentPending = -1;
static unsigned torrentPendingGen;

static void *resolveTorrentChosen(void *u) {
  TorrentJob *j = u;
  j->result = stream_resolve_chosen(j->idx_, j->genList, j->url,
                                           sizeof j->url, j->service,
                                           sizeof j->service, &j->pct);
  atomic_store_explicit(&j->state, 2, memory_order_release);
  return NULL;
}
static int startTorrentJob(int idx_, unsigned genList) {
  TorrentJob *j = &torrentJob;
  if (threadTorrentLive) {
    torrentPending = idx_;
    torrentPendingGen = genList;
    return 1;
  }
  j->idx_ = idx_; j->genList = genList; j->session = torrentSession;
  j->result = 0; j->pct = -1; j->url[0] = 0; j->service[0] = 0;
  atomic_store_explicit(&j->state, 1, memory_order_release);
  if (pthread_create(&threadTorrent, NULL, resolveTorrentChosen, j) != 0) {
    atomic_store_explicit(&j->state, 0, memory_order_release);
    return -1;
  }
  threadTorrentLive = 1;
  return 0;
}
// A escolha manual de um torrent: abre o player em "carregando" (quem chama
// ja abriu) e pede a url ao debrid.
static void requestTorrentChosen(int idx_) {
  torrentSession++;
  torrentPending = -1;
  if (startTorrentJob(idx_, stream_list_gen()) < 0) {
    player_error_source();
    return;
  }
  player_toast(i18n("Asking the debrid service for the torrent…"), 5000);
}
static void processTorrentJob(void) {
  TorrentJob *j = &torrentJob;
  int valid;
  if (!threadTorrentLive ||
      atomic_load_explicit(&j->state, memory_order_acquire) != 2)
    return;
  pthread_join(threadTorrent, NULL);
  threadTorrentLive = 0;
  atomic_store_explicit(&j->state, 0, memory_order_release);
  // A resposta so vale para a MESMA escolha, na mesma lista, com o player
  // ainda esperando por ela: um episodio novo, outra fonte escolhida ou o
  // player fechado no meio fazem a resposta velha nao tocar nada.
  valid = j->session == torrentSession && player_is_open() && !player_wants_quit() &&
           stream_current() == j->idx_ && stream_list_gen() == j->genList;
  if (valid) {
    if (j->result == 1 && j->url[0]) {
      player_set_source(j->url);
    } else if (j->result == DEBRID_DOWNLOADING) {
      char title_text[160];
      const char *serv = j->service[0] ? j->service : "debrid";
      if (j->pct >= 0)
        snprintf(title_text, sizeof title_text, i18n("%s is downloading this torrent (%d%%)"),
                 serv, j->pct);
      else
        snprintf(title_text, sizeof title_text, i18n("%s is downloading this torrent"), serv);
      player_error_source_reason(title_text,
          i18n("It stays in your account: pick this source again in a few minutes."));
    } else if (j->result == 0 && debrid_no_plan()) {
      player_error_source_reason(i18n(debrid_no_plan_phrase(debrid_no_plan())),
          i18n("Open Sources to pick a direct source."));
    } else if (j->result == 0) {
      player_error_source_reason(i18n("The debrid service couldn't open this torrent"),
          i18n("Open Sources to pick another option."));
    } else {
      player_error_source();
    }
  }
  if (torrentPending >= 0) {
    int i = torrentPending;
    torrentPending = -1;
    if (startTorrentJob(i, torrentPendingGen) < 0 && player_is_open())
      player_error_source();
  }
}

// Filme/serie nao tem o watchdog de canal porque nao ha troca de emissora.
// Ainda assim a sonda de URL nao prova que o decoder vai aceitar o arquivo:
// alguns links respondem HTTP 200 e o uMS fica em load sem erro. Se o
// automatico caiu nesse caso, tira a candidata da fila e verifica a proxima;
// escolha manual fica intacta.
// Pede a verificacao da proxima candidata automatica, com a sessao do player
// aberta. 0 quando nem deu para pedir (ja mostrou o erro).
static int requestNextSourceVOD(void) {
  unsigned gen = newGenSource();
  waitingSource = 2;
  sourceRequestGen = gen;
  sourceChosen = -2;
  clearSourcePending();
  if (requestSourceJob(FJOB_ADDON, gen, NULL, 0) < 0) {
    waitingSource = 0;
    clearSourceVOD();
    player_error_source();
    return 0;
  }
  return 1;
}
static void tryNextSourceVOD(void) {
  Uint32 since;
  int current, reason = 0;
  if (!sourceVODAuto || player_id_channel()[0] || !player_is_open() ||
      player_wants_quit() || waitingSource != 0 || !sourceVODSince) return;
  since = SDL_GetTicks() - sourceVODSince;
  if (video_failed() || player_source_failed()) reason = 1;
  else if (player_loading() && since > VOD_SOURCE_DEADLINE_MS) reason = 2;
  else if (video_buffering_ms() > VOD_SOURCE_BUFFER_MS) reason = 3;
  if (!reason) return;

  current = stream_current();
  if (current >= 0) stream_auto_delete(current);
  if (sourceVODAttempts >= VOD_SOURCE_MAX_ATTEMPTS ||
      stream_auto() < 0) {
    printf("[source] auto VOD has no next candidate (reason=%d, %d of %d)\n",
           reason, sourceVODAttempts, VOD_SOURCE_MAX_ATTEMPTS);
    sourceVODAuto = 0;
    player_error_source();
    return;
  }
  if (!requestNextSourceVOD()) return;
  printf("[source] auto VOD discarded %d; checking next (%d/%d)\n",
         current, sourceVODAttempts + 1, VOD_SOURCE_MAX_ATTEMPTS);
  milestone("fonte VOD travou; tentando proxima");
}

// TOCAR UM CANAL, direto — o "OK assiste" do guia e o zap do CH+/-.
//
// O guia entrega um CatItem pronto (id completo do addon, tipo "channel"):
// canal que ja passou pelo catalogo ganha o indice dele, os demais entram por
// cat_append — o player le tudo de cat_item. Reusa o mesmo encerramento
// do episodio seguinte: o fluxo antigo para antes de o novo pedir fonte, e
// waitingSource=1 manda a escolha para stream_first_good, como o
// Reproduzir do detalhe — sem folha de fontes no meio, que para um canal ao
// vivo so atrapalharia o zapear.
static void playChannel(const CatItem *it) {
  int ni;
  if (!it || !it->imdb[0]) return;
  ni = cat_index_by_imdb(it->imdb);
  if (ni < 0) ni = cat_append(it);
  if (ni < 0) return;
  clearSourceVOD();
  if (player_is_open()) player_end();
  player_open(ni, NULL);
  // cat_append e cat_set_all correm juntos: se uma republicacao
  // atravessou os dois, ni ja nao e o canal. A marca garante a sessao.
  player_mark_channel(it);
  newGenSource();        // invalida qualquer resolver do canal anterior
  clearSourcePending();
  channelSourceIdx = -1;             // canal novo: watchdog arma de novo no fim da busca
  stalkerAttempts = 0;          // canal novo: o teto de renovacao recomeca
  stalkerRenewing = 0;            // resposta de renovacao antiga sera descartada
  // Canal de portal nao esta em addon nenhum: perguntar seria esperar o prazo
  // de todos eles para receber lista vazia, com a pessoa olhando "carregando".
  if (!stalker_e_id(it->imdb) && !xtream_e_id(it->imdb)) {
    // So o addon que publicou o canal responde por ele; ver targetBase em
    // addons.c e o que o FrostView fora do ar custava.
    addons_set_origin(guide_channel_origin());
    addons_fetch(it->imdb, "tv");
    addons_set_origin(NULL);
  }
  waitingSource = 1;
  milestone("guia: buscando fontes do canal");
}

// O CANAL NO AR VAI PARA O GUIA, sem recarregar (25/09/2026). O mesmo fluxo
// muda so de retangulo: da tela cheia (ou do PiP de canto) para o preview
// 800x450, com a janela andando em degraus (player_minimize_to_guide). O
// guia foca a linha do canal e deixa de seguir o foco com o preview — so OK
// em outro canal troca o que toca. E o caminho de: Voltar num canal aberto
// pelo guia, Azul na faixa do mini guia, e Guia na barra com o PiP no ar.
static void guideWithChannelNoAr(void) {
  char id[80];
  float x, y, w, h;
  snprintf(id, sizeof id, "%s", player_id_channel());
  guide_preview_rect(&x, &y, &w, &h);
  if (player_mini_active()) player_mini_no_guide(x, y, w, h);
  else player_minimize_to_guide(x, y, w, h);
  if (screen != SCREEN_GUIDE || !guide_is_open()) {
    if (screen == SCREEN_GUIDE) guide_open();
    else swapScreen(SCREEN_GUIDE);
  }
  guide_adopt_channel(id);
  printf("[guide] on-air channel went to the preview, no reload\n");
  fflush(stdout);
}

// A home carregou? Sem arte no pacote ela nao carrega, e ate agora isso
// DERRUBAVA o app: app_start devolvia 0 e o main saia com codigo 1. Num
// pacote de dono isso nunca acontecia porque a arte ia junto; num pacote
// distribuivel, que nao pode levar arte nem credencial de ninguem, esse era o
// comportamento da PRIMEIRA execucao de todo mundo — o app abria e fechava,
// antes mesmo da tela de login.
static int homeReady;

int app_start(const char *dirArt) {
  diagnostics_recover_checkpoint();
  homeReady = home_start(dirArt);
  whatsnew148_dir(dirArt);
  if (!homeReady)
    printf("[app] no art in the package: home only shows after the first sync\n");
  menu_start();
  profile_start();
  // ANTES do primeiro sync e da primeira descoberta: saved_apply_catalog
  // marca `inList` no catalogo do cache, entao o painel e a Biblioteca ja
  // abrem certos no primeiro quadro. Ler depois faria a lista local piscar.
  saved_start();
  // AS LISTAS FIXADAS, PELO MESMO MOTIVO E ANTES DA PRIMEIRA HOME. Uma lista do
  // Trakt que a Biblioteca levou para a Home so vira fileira quando lst_start
  // reinjeta a pasta dela em collections.c; chamando isto so ao ABRIR a Biblioteca,
  // a fileira sumiria da home a cada reinicio ate a pessoa passar por la.
  lst_start();
  schedule_start();
  // A FONTE LEMBRADA, do mesmo jeito e pelo mesmo motivo: ela e lida antes do
  // primeiro Reproduzir, que pode acontecer segundos depois do arranque quando
  // a pessoa abre direto no "Continuar assistindo".
  source_pref_start();
  // A ARTE ESCOLHIDA A MAO (#142) tambem, antes do primeiro destaque: sem ela
  // lida, o hero abriria na foto automatica e trocaria no quadro seguinte.
  art_pick_start();
  // MESMA RAZAO, OUTRA LISTA: o cache de recomendacoes guarda titulo e poster,
  // entao a aba Social do painel AZUL desenha no primeiro quadro, antes de
  // existir catalogo e antes de a rede responder. Isto nao abre conexao — quem
  // faz isso e recommend_verify, la embaixo, com a home ja de pe.
  recommend_start();
  // Sem conta, o app abre no login. Com sessao gravada ele nem passa por ela —
  // pedir o codigo de novo a cada arranque seria o mesmo que nao ter gravado.
  if (session_logged_in()) {
    screen = SCREEN_HOME;
    // Com sessao gravada o ciclo comeca no arranque: e ele que traz os addons
    // e o Trakt da pessoa, sem os quais a home mostra so o que veio no pacote.
    sync_start();
    // A ESCOLHA DE PERFIL ABRE AQUI, e nao daqui a alguns segundos.
    //
    // Ela ja aparecia em conta com mais de um perfil, mas so quando o sync
    // respondia: a home aparecia primeiro e era COBERTA depois — o pior dos
    // dois mundos, porque a pessoa via a lista de outro perfil por um instante.
    // Com o cache de perfis lido em profiles_load_active() a pergunta ja pode
    // ser feita no primeiro quadro.
    //
    // Isto NAO custa nada ao arranque medido: home_start() ali em cima ja
    // montou a home do cache ("catalogo do cache na tela", 844 ms na TV) antes
    // desta linha, e o laco de atualizacao continua alimentando a home por tras
    // da tela de escolha. A tela e uma CAMADA na frente de uma home pronta, nao
    // uma etapa antes dela.
    if (profiles_needs_choose()) {
      screen = SCREEN_CHOICE_PROFILE;
      profileBefore = profiles_active();
      profile_picker_start();
    }
  } else {
    screen = SCREEN_LOGIN;
    login_start();
  }
  return 1;
}

void app_event(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { quit = 1; return; }
  if (crash_event(e)) return;   // crash report of the previous session (crash.c)

  // A explicacao de primeira abertura bloqueia o restante da interface ate
  // ser reconhecida ou fechada. Ela aparece na Home, mas pertence ao fluxo de
  // Diagnostico e por isso precisa vir antes de qualquer atalho global.
  if (diagnostics_intro_is_open()) {
    diagnostics_intro_event(e);
    return;
  }

  // O PAINEL DE LOG VEM ANTES DE TUDO, inclusive do login.
  //
  // Ele e uma ferramenta de diagnostico, e o momento em que mais se precisa
  // dela e justamente aquele em que o app esta preso numa tela — o travamento
  // que motivou o painel DOM do Tizen aconteceu NO LOGIN. Roteado depois do
  // login, a tecla vermelha nao chegaria ali e o painel seria inutil onde ele
  // mais importa. Enquanto aberto ele engole todo o teclado, incluindo o KEYUP
  // do toque que o abriu ou fechou (ver a nota da armadilha em log.c).
  if (log_event(e)) return;
  // A CENTRAL DE AVISOS vem logo depois do painel de log: com o toast na tela
  // AZUL/CH+ abrem a lista, e com a lista aberta ela come o teclado. Fora
  // desses dois estados ela nao toca em nada (ver notices.h).
  if (notices_event(e)) return;
  // O CARTAO DO LEMBRETE DE PROGRAMA, em qualquer tela: com ele de pe as
  // setas laterais, o OK e o Voltar sao dele (ver guide_reminder.h).
  if (glem_event(e)) return;

  // O login vem antes de tudo, inclusive do player: enquanto nao ha conta o
  // resto do app nao tem dado nenhum para operar. A escolha de perfil vem logo
  // depois, porque e ela que define para QUEM o resto do app vai sincronizar.
  if (screen == SCREEN_LOGIN)          { login_event(e);     return; }
  if (screen == SCREEN_CHOICE_PROFILE) { profile_picker_event(e); return; }
  if (enteringProfile) return;

  // ALTERNA O PAINEL DE SALVOS, COM REPOUSO — e o repouso e o conserto.
  //
  // A TECLA AZUL MUDOU DE DONO. Ate esta versao ela abria o painel "Sua
  // atividade" (perfil_abrir_lateral), um resumo de minutos assistidos. Agora
  // abre "Salvos". A troca foi pedida assim: o atalho mais rapido do controle
  // deve responder "o que eu guardei para ver?", que leva a uma acao, e nao
  // "quantos minutos assisti?", que e relatorio. Quem apertava a AZUL por
  // habito e avisado uma vez pelo explicador de saved_intro.c.
  //
  // `!e->key.repeat` sozinho nao segura uma tecla SEGURADA num controle de TV.
  // A bandeira `repeat` do SDL vale para a repeticao que o PROPRIO SDL gera a
  // partir de um teclado; o firmware da TV manda a tecla segurada como uma
  // sequencia de KEYDOWNs SEPARADOS, cada um com repeat=0. Este bloco entao
  // alternava abre/fecha/abre/fecha varias vezes por segundo, e o que a pessoa
  // ve e o painel do nome dela "aparecendo e sumindo rapido demais para
  // escolher alguma coisa" — o relato do issue #11.
  //
  // 400 ms: acima do intervalo de repeticao de qualquer controle e bem abaixo
  // de dois toques deliberados. Vale para os dois sentidos (abrir e fechar),
  // porque o defeito nao distingue: o segundo evento e que sobra.
  if(e->type==SDL_KEYDOWN && !e->key.repeat &&
     (e->key.keysym.sym==SDLK_s || e->key.keysym.scancode==NV_SCANCODE_BLUE) &&
     screen==SCREEN_HOME && !player_is_open() && !player_mini_active() &&
     !detail_is_open() && !see_all_is_open() && !menu_is_open()) {
    static Uint32 lastTouch;
    Uint32 nowKey = SDL_GetTicks();
    if (nowKey - lastTouch < 400) return;   // repeticao do firmware
    lastTouch = nowKey;
    if(spanel_is_open())spanel_close();
    else spanel_open();
    return;
  }

  // O EXPLICADOR DE PRIMEIRA VEZ E O MAIS ALTO de todos, depois do login. Ele
  // aparece uma unica vez e faz uma pergunta; qualquer coisa respondendo por
  // baixo dele moveria o foco de uma tela que a pessoa nem esta vendo.
  if (sintro_is_open()) { sintro_event(e); return; }
  // O cartao de novidades e o outro "primeira vez": mesmo motivo, mesma altura.
  // A PERGUNTA DO PiP vem ANTES dele: ela decide o destino de um video que
  // esta no ar — o Voltar aqui escolhe "fechar o video", nao so fecha cartao.
  if (pip_intro_is_open()) { pip_intro_event(e); return; }
  if (whatsnew_is_open()) { whatsnew_event(e); return; }
  // O cartao da 1.1 vem logo depois, e come esquerda/direita como o do Social:
  // sao sete paginas, e deixar a tecla vazar moveria o foco da home debaixo
  // dele. O OK dele AVANCA e so fecha na ultima pagina — ver whatsnew11.c.
  if (whatsnew11_is_open()) { whatsnew11_event(e); return; }
  if (whatsnew12_is_open()) { whatsnew12_event(e); return; }
  if (whatsnew13_is_open()) { whatsnew13_event(e); return; }
  if (whatsnew131_is_open()) { whatsnew131_event(e); return; }
  if (whatsnew132_is_open()) { whatsnew132_event(e); return; }
  if (whatsnew133_is_open()) { whatsnew133_event(e); return; }
  if (whatsnew134_is_open()) { whatsnew134_event(e); return; }
  if (whatsnew139_is_open()) { whatsnew139_event(e); return; }
  // O DA 1.4.2 VEM ANTES DO DA 1.4, e so um dos dois aparece (ver
  // whatsnew142.c). "Rodar o diagnostico" abre a tela AQUI, no mesmo evento:
  // deixar para o quadro seguinte daria ao proximo cartao da fila (telemetria)
  // a chance de abrir por cima da tela nova.
  if (whatsnew142_is_open()) {
    whatsnew142_event(e);
    if (whatsnew142_asked_diagnostics()) {
      diagDaHome = 1;
      swapScreen(SCREEN_DIAGNOSTICS);
      menu_set_dest(MENU_SETTINGS);
    }
    return;
  }
  // O DA 1.4.8 abre Ajustes (na cor) ou o teste de velocidade AQUI, no mesmo
  // evento, pelo mesmo motivo do da 1.4.2 logo acima.
  if (whatsnew148_is_open()) {
    whatsnew148_event(e);
    switch (whatsnew148_request()) {
      case N148_ASKED_COLOR:
        settings_open_in_color();
        swapScreen(SCREEN_SETTINGS);
        menu_set_dest(MENU_SETTINGS);
        break;
      case N148_ASKED_SPEED:
        // Mesmo caminho do atalho de Ajustes, mas o Voltar devolve a home, de
        // onde a pessoa veio (diagDaHome), como o do cartao da 1.4.2.
        diagDaHome = 1;
        diagnostics_open_speed();
        swapScreen(SCREEN_DIAGNOSTICS);
        menu_set_dest(MENU_SETTINGS);
        break;
      default: break;
    }
    return;
  }
  if (whatsnew1312_is_open()) { whatsnew1312_event(e); return; }
  if (telemetry_is_open()) { telemetry_event(e); return; }
  // O explicador do Social e da mesma familia, e come esquerda/direita:
  // deixar a tecla vazar para a home moveria o foco dela debaixo do cartao.
  if (rec_intro_is_open()) { rec_intro_event(e); return; }
  if (update_is_open()) { update_event(e); return; }
  if (schedule_notice_is_open()) { schedule_notice_event(e); return; }
  if (recommend_is_open()) { recommend_event(e); return; }
  // A MODAL DE RECOMENDAR fica acima do detalhe, do menu do cartaz e do
  // painel da tecla AZUL — as tres portas que a abrem. Abaixo do cartao de
  // aviso, que e uma pergunta sobre outra recomendacao.
  if (rec_send_is_open()) { rec_send_event(e); return; }

  // A folha de fontes fica acima de tudo: ela e uma pergunta, e enquanto ela
  // esta em pe nada mais deve responder ao D-pad.
  if (!episodes_is_open() && !stream_sheet_is_open() && !guide_overlay_is_open() &&
      tracks_time_event(e)) return;
  if (tracks_is_open()) { tracks_event(e); return; }
  if (episodes_is_open()) { episodes_event(e); return; }
  if (stream_sheet_is_open()) { stream_sheet_event(e); return; }
  // O OVERLAY DO GUIA fica acima do player: aberto, ele e quem recebe o D-pad
  // (e o KEYUP do OK longo que marca favorito — por isso esta guarda vem antes
  // do player e nao dentro do switch de telas).
  if (guide_overlay_is_open()) { guide_event(e); return; }
  // MINI-PLAYER (PiP): o canal segue no canto POR TODA A HOME. Voltar numa
  // tela qualquer so a faz recuar um nivel e a miniatura segue no ar — so na
  // home, sem nada por cima, Voltar nao tem mais para onde ir e ai ele e do
  // PiP, fechando de vez (o gesto do mini-player do YouTube na TV). AZUL
  // devolve a tela cheia sem rebuscar fonte; CH+/- zapeia sem sair do canto.
  //
  // SCREEN_GUIDE (bucket C / PiP no guia): Azul e CH+/- ja caem aqui ANTES de
  // guide_event — restaurar e zapar com o guia tela cheia aberto. Voltar
  // continua com o guia (sair do guia, PiP segue), como um nivel de navegacao.
  if (player_mini_active() && !player_mini_no_guide_active() && e->type == SDL_KEYDOWN) {
    SDL_Keycode mk = e->key.keysym.sym;
    int msc = e->key.keysym.scancode;
    if ((mk == SDLK_AC_BACK || mk == SDLK_ESCAPE || mk == SDLK_BACKSPACE ||
         mk == SDLK_DELETE || msc == NV_SCANCODE_BACK) &&
        screen == SCREEN_HOME && !detail_is_open() && !spanel_is_open() &&
        !menu_is_open() && !ctx_is_open() && !see_all_is_open()) {
      player_close_mini(); return;
    }
    if (mk == SDLK_s || msc == NV_SCANCODE_BLUE) { player_restore(); return; }
    if (msc == NV_SCANCODE_CH_UP || msc == NV_SCANCODE_CH_DOWN) {
      const char *id = player_id_channel();
      CatItem it;
      if (id[0] && waitingSource != 2 &&
          guide_zap(id, msc == NV_SCANCODE_CH_UP ? 1 : -1, &it)) {
        player_keep_mini();
        playChannel(&it);
      }
      return;
    }
  }
  // O PiP continua podendo acompanhar a navegacao, mas a barra nao pode
  // capturar o D-pad por cima dele. Se um canal foi minimizado enquanto a
  // barra estava em animacao, fecha a camada antes de devolver as teclas.
  if (player_mini_active() && menu_is_open()) {
    menu_close();
    return;
  }
  // CIMA na borda superior entrega o foco a navegacao que fica acima da tela.
  if (e->type == SDL_KEYDOWN)
    leftByUp = (e->key.keysym.sym == SDLK_UP);
  if (player_is_open()) { player_event(e); return; }
  if (detail_is_open()) { detail_event(e); return; }
  // O MENU DO CARTAZ ABERTO PELO PAINEL (segurar OK numa linha de Salvos)
  // fica por cima dele: com os dois no ar, a tecla e do menu.
  if (spanel_is_open()) {
    if (ctx_is_open()) ctx_event(e); else spanel_event(e);
    return;
  }
  if (menu_is_open())   { menu_event(e);   return; }
  // "Ver tudo" fica ENTRE a home e o detalhe: ela cobre a home e o detalhe
  // cobre ela. Por isso vem depois do detalhe e antes do roteamento por tela.
  // O menu do cartaz fica ACIMA de tudo que a home mostra: ele e modal.
  if (ctx_is_open())     { ctx_event(e);     return; }
  if (see_all_is_open()) { see_all_event(e); return; }

  switch (screen) {
    case SCREEN_EXPLORE:   explore_event(e);   break;
    case SCREEN_GUIDE:       guide_event(e);       break;
    case SCREEN_SEARCH:      search_event(e);      break;
    case SCREEN_DISCOVER: showcase_event(e);  break;
    case SCREEN_LIBRARY: library_event(e); break;
    case SCREEN_SCHEDULE:     schedule_ui_event(e);   break;
    case SCREEN_PROFILE:     profile_event(e);     break;
    case SCREEN_SOCIAL:     social_event(e);     break;
    case SCREEN_ADDONS:     addons_ui_event(e);   break;
    case SCREEN_SETTINGS:    settings_event(e);    break;
    case SCREEN_DIAGNOSTICS: diagnostics_event(e); break;
    default:              home_event(e);       break;
  }

  // Cima no destaque ou esquerda no primeiro card abre a navegacao superior
  // no mesmo evento; adiar um quadro entregaria a proxima seta a Home.
  if (screen == SCREEN_HOME && home_asked_menu() && sidebar_allowed()) {
    menu_open();
    leftByUp = 0;
  }
}

// A tela de detalhe pode pedir para abrir OUTRO titulo (um credito da
// filmografia de um ator, um item de "Mais como este"). Quem troca e aqui, e
// nao ela: reabrir a si mesma no meio do proprio desenho e o tipo de coisa que
// quebra em silencio, e o roteador ja e o unico lugar que sabe abrir titulo.
// O botao do olho: marcar como ASSISTIDO. Grava progresso cheio no arquivo do
// app e avisa o Trakt, que e a fonte que o dono usa nos outros aparelhos. Fica
// no roteador pelo mesmo motivo de tudo mais: e ele que conhece catalogo e
// Trakt, e a tela de detalhe nao precisa conhecer nenhum dos dois.
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);
static void markWatchedIfRequested(void) {
  const CatItem *c;
  int i;
  if (!detail_asked_watched()) return;
  i = detail_index();
  c = cat_item(i);
  if (!c) return;
  // ALTERNA, e manda para o HISTORICO do Trakt.
  //
  // Estava chamando trakt_mark (que e /scrobble/pause) com duracao 1.0 — e
  // aquela funcao comeca com `durSec <= 1.0 -> return`. O botao mudava so o
  // espelho local e o Trakt NUNCA era informado: parecia funcionar e nao
  // funcionava. Agora vai por /sync/history, que e o endpoint de "assisti".
  //
  // E alterna em vez de so marcar: o icone ja mostra os dois estados, entao um
  // botao que so soma nao teria como desfazer um toque errado.
  // Antes: cat_save_progress(i, ..., 1.0). A guarda `durSec <= 1.0` daquela
  // funcao devolvia antes de gravar — o espelho local nunca mudava, so o Trakt.
  // Sem duracao conhecida do item, usa-se uma hora inteira como sentinela: o
  // que importa e a porcentagem (100% ou 0%), e e isso que sync e fileira leem.
  // THE STATE IS THE ONE THE EYE SHOWS (cat_item_watched): progress on this TV
  // OR the watched history (Trakt/account, IMDb or TMDB id). It read only the
  // progress, so a movie watched on Trakt long ago showed "watched" nowhere and
  // the press marked it again instead of unmarking.
  //
  // UNMARKING DELETES THE PROGRESS RECORD. It wrote a 0-second record, and
  // prog_write_log_local refuses anything under 1 s: the 100% record
  // stayed, the eye stayed open, and the movie could never be unmarked
  // (Roro, 2026-12-09).
  { int watched = cat_item_watched(c);
    const double dur = 3600.0;
    if (watched) {
      char key2[192];
      prog_key(key2, sizeof key2, c->imdb, 0, 0);
      prog_mark_removed(c->imdb);
      sync_progress_remove(key2);
      trakt_playback_remove(c->imdb);
      cat_reset_progress(i);
    } else {
      cat_save_progress(i, dur, dur);
    }
    cat_item_set_watched(c, !watched);
    if (c->imdb[0]) {
      trakt_watched_kind(c->imdb, c->kind, !watched);
      // SIMKL E CONTA NUVIO tambem (watched.c), cada um se vinculado. O Trakt
      // segue pela linha acima; o historico local ja foi escrito logo acima,
      // para o olho e a marca da Home seguirem o toque na hora.
      watched_title(c->imdb, c->kind, c->seasons, c->nSeasons, !watched,
                   watched_dests());
    }
    printf("[app] watched %s: %s\n", watched ? "unmarked" : "marked",
           c->title_text); fflush(stdout); }
}

static void swapOfTitleIfRequested(void) {
  int target = detail_asked_open();
  if (target >= 0) { openByIndex(target); return; }
  // Titulo que veio de FORA do catalogo: a descoberta buscou o meta num fio e
  // avisa aqui quando ele entrou. Abrir no fio da rede seria mexer na tela de
  // outro fio; este e o unico lugar que abre titulo.
  { int new_one = desc_title_ready();
    // Pedido de dentro do PLAYER (relacionado que nao esta no catalogo): o
    // detalhe abria por baixo do video e ninguem via — "clico e nao faz nada".
    // O caminho do titulo que JA esta no catalogo (posplay_asked_title)
    // encerra o player antes; este faz o mesmo.
    if (new_one >= 0) { if (player_is_open()) player_end(); openByIndex(new_one); } }
}

void app_update(float dt, Uint32 now) {
  // Animacoes reduzidas valem para TODA mola e rampa do app (anim.h), nao so
  // para as telas que lembravam de perguntar. Uma leitura por quadro.
  anim_policy_reduced = settings_animations_reduced();
  // SCREENSAVER: never over playback (player, channel mini player, a
  // full-screen trailer) nor over the login, which has a code to read.
  screensaver_update(dt, now,
                     player_is_open() || player_mini_active() || trailer_full() ||
                     screen == SCREEN_LOGIN);
  diagnostics_intro_update(dt, now);
  cancelSourceIfLeft();
  processSourceJob();
  // A QUALIDADE DA IMAGEM CHEGA AOS DOIS MODULOS QUE A CONSOMEM, e so quando
  // muda. tex_cache e artehero nao incluem settings.h de proposito: o cache de
  // texturas e a politica de url nao tem por que saber que existe uma tela de
  // Ajustes — quem sabe as duas coisas e o roteador.
  { static int whichApplied = -1;
    int q = settings_quality_image();
    if (q != whichApplied) {
      whichApplied = q;
      tex_quality(q);
      hero_art_quality(q);
    } }
  // O backend precisa progredir mesmo no login, perfis e transicoes que
  // retornam cedo: seek pendente no Tizen e prazo de recuo DV no webOS.
  video_pump();
  if (screen == SCREEN_LOGIN) {
    login_update(dt, now);
    // A troca so acontece AQUI, quando a sessao existe de verdade — nao no
    // instante em que o servidor respondeu. Assim a home nunca abre com uma
    // sessao pela metade.
    if (login_done()) {
      // Logo apos entrar, o primeiro ciclo de sync: e ele que descobre quantos
      // perfis a conta tem, e sem isso a tela de escolha nao teria o que
      // mostrar.
      sync_reapply_settings();
      sync_start();
      screen = SCREEN_CHOICE_PROFILE;
      profileBefore = profiles_active();
      profile_picker_start();
      menu_set_dest(MENU_START);
    }
    return;
  }

  // Sessao perdida no meio do uso (renovacao recusada): voltar ao login e a
  // unica saida honesta. Continuar na home mostraria o catalogo de exemplo do
  // pacote como se fosse o da pessoa.
  if (!session_logged_in()) {
    invalidateProfile();
    screen = SCREEN_LOGIN;
    login_start();
    return;
  }

  // Os vinculos de Trakt e Simkl avancam TODO quadro, em qualquer tela: os dois
  // fazem poll. MEDIDO na TV: estas duas linhas viviam dentro do `if` da tela
  // de perfil (a indentacao enganava), entao o poll so rodava ali — em Ajustes,
  // onde o vinculo e feito, "Aguardando a autorizacao" nunca saia do lugar
  // mesmo com a pessoa ja tendo autorizado no celular.
  trakt_auth_step((unsigned)now);
  simkl_auth_step((unsigned)now);

  if (screen == SCREEN_CHOICE_PROFILE) {
    // A Home continua carregando atras desta tela. Nenhum OK longo nem menu
    // contextual do perfil anterior pode sobreviver a essa transicao.
    home_cancel_interaction();
    ctx_close();
    sync_step((unsigned)now);
    // A HOME CONTINUA SE MONTANDO POR TRAS DA PERGUNTA.
    //
    // home_update() comeca com syncRows(), que e quem transforma
    // o catalogo em fileiras. Sem esta linha, o catalogo que chega do cache e
    // da rede enquanto a tela de escolha esta em pe ficaria parado, e a home so
    // comecaria a montar DEPOIS da escolha — a pergunta cobraria do arranque os
    // segundos que o cache de 844 ms existe para economizar. Custa uma
    // atualizacao sem desenho: a tela de escolha e opaca e a home nao e pintada
    // aqui (ver drawScreens).
    home_update(dt, now);
    profile_picker_update(dt, now);
    if (profile_picker_asked_repeat()) { sync_start(); return; }
    if (profile_picker_wants_quit()) {
      if (profile_picker_mode_manage()) {
        profiles_keep_active();
        profile_picker_resume_active();
        screen = SCREEN_SETTINGS;
        menu_set_dest(MENU_SETTINGS);
        return;
      }
      if (profileSwapByBar) {
        profileSwapByBar = 0;
        profiles_keep_active();
        profile_picker_resume_active();
        screen = profileBackScreen;
        menu_set_dest(screen == SCREEN_SETTINGS ? MENU_SETTINGS :
                            screen == SCREEN_SEARCH ? MENU_FETCH :
                            screen == SCREEN_DISCOVER ? MENU_DISCOVER :
                            screen == SCREEN_LIBRARY ? MENU_LIBRARY :
                            screen == SCREEN_SCHEDULE ? MENU_SCHEDULE : MENU_START);
        return;
      }
      // Voltar = "segue com quem ja estava". So vale quando ha uma escolha
      // gravada e ela nao esta atras de um PIN — senao o Voltar entraria no
      // perfil 1 por acidente, ou seria a chave da fechadura.
      if (profiles_can_dismiss()) {
        profiles_keep_active();
        profile_picker_resume_active();
        // A tela de escolha pode ter parado o primeiro ciclo enquanto ainda
        // aguardava uma resposta. Idempotente quando ele ja esta rodando.
        sync_start();
        screen = SCREEN_HOME;
        enteringProfile = 1;
        enteringProfileEm = now;
        cat_swap_resume(NULL, 0);
        sync_step((unsigned)now);
        desc_redo_resume();
        menu_set_dest(MENU_START);
      }
      return;
    }
    if (profile_picker_done()) {
      profileSwapByBar = 0;
      // O perfil mudou o destino do sync: rodar de novo traz os addons e o
      // progresso DESTE perfil, e nao os do perfil anterior que o primeiro
      // ciclo pegou. So quando MUDOU: confirmar o mesmo perfil e o caso comum
      // agora que a tela abre a cada arranque, e recarregar tudo ali seria
      // cobrar o preco de uma troca em toda abertura do app.
      // O CICLO PRECISA CONTINUAR MESMO QUANDO O PERFIL NAO MUDOU, e foi isso
      // que eu errei ao economizar aqui.
      //
      // run() PARA depois de profiles_pull() quando ha escolha pendente — o
      // sync fica interrompido justamente esperando esta tela. Se confirmar o
      // mesmo perfil nao reinicia nada, o ciclo nunca termina e a conta NAO
      // SINCRONIZA a sessao inteira: os addons, o Trakt e o progresso ficam nos
      // do cache da abertura anterior. Medido na TV do dono: ele acrescentou um
      // addon na conta, confirmou o mesmo perfil, e o app seguiu listando os 4
      // addons antigos, com "[sync] ciclo interrompido" como ultima linha.
      // Confirmar o mesmo perfil e o caso COMUM, entao o defeito valia para
      // quase toda abertura de quem tem mais de um perfil.
      //
      // O que continua condicionado a troca e so o CARO: invalidateProfile()
      // joga fora o que ja foi carregado, e reaplicar ajustes so faz sentido
      // quando o destino mudou.
      if (profiles_active() != profileBefore) {
        invalidateProfile();
        // A lista de plugins e por perfil; nao consultar fontes do perfil
        // anterior enquanto a sincronizacao do novo ainda esta em andamento.
        plugins_set_list(NULL,0);
        plugins_local_profile(profiles_owner(),profiles_active_plugins());
        sync_reapply_settings();
        // E A FILEIRA DE CONTINUAR, que invalidateProfile() nao alcanca.
        //
        // invalidateProfile() so zera a tela de Perfil/Stats. Quem refaz o
        // "Continuar assistindo" e desc_redo_resume(), chamada em apenas
        // dois lugares: o fim de uma reproducao (player.c) e sync.c, sob
        // `if (sync_progress_apply(NULL) > 0)`. E ai esta o defeito: progresso.txt
        // guarda TODOS os perfis num arquivo so, e prog_apply_remote devolve
        // 0 quando o registro que veio nao e mais novo que o que ja esta em
        // disco. Voltar para um perfil JA SINCRONIZADO nao traz novidade
        // nenhuma -> 0 -> a fileira nunca era refeita e continuava mostrando a
        // do perfil anterior. Relatado por um testador na exp.4: abriu no
        // perfil 2, trocou para o 1, e o "Continuar assistindo" seguiu sendo o
        // do 2.
        //
        // Aqui NAO se pergunta se o sync trouxe algo: o perfil mudou, e isso
        // por si so ja torna a fileira na tela a fileira errada. A leitura em
        // si sempre esteve certa (prog_read filtra por profiles_active()); o que
        // faltava era o pedido de refazer.
        // A refazagem ocorre abaixo, depois de aplicar os addons preparados.
      }
      // O TRAKT E O SIMKL TAMBEM SAO DO PERFIL. O vinculo local era um so por
      // aparelho e o perfil 2 seguia com o Trakt do 1 — watchlist, historico,
      // "continuar" e as fileiras do Trakt (relato do dono na C9). Aqui a
      // credencial do perfil anterior sai da memoria e entra a deste, ou
      // nenhuma; a da conta, se o perfil tiver, chega pelo sync_start abaixo.
      // Quando algum dos dois estava ou ficou ligado, as fileiras na tela sao do
      // perfil errado e a home inteira e remontada — desc_redo_resume so
      // refaz o "Continuar", e a watchlist e as listas do Trakt ficariam.
      //
      // FORA do `if` acima de proposito: as duas comparam com o perfil DELAS, nao
      // com profileBefore, e devolvem 0 sem mexer em nada quando ja estao certas.
      restriction_load(profiles_active());
      queue_load(profiles_active());
      sub_pref_load(profiles_active());
      sub_memo_load(profiles_active());
      settings_sync_rating();
      { int tk = trakt_auth_swap_profile(profiles_active());
        int sk = simkl_auth_swap_profile(profiles_active());
        if (sk) simkl_forget();
        if (tk || sk) desc_repeat(); }
      cat_swap_resume(NULL, 0);
      // A leitura da lista ja terminou em paralelo com a escolha. Aplicar
      // agora evita esperar o ciclo inteiro de sync para usar o addon.
      sync_step((unsigned)now);
      desc_redo_resume();
      sync_start();
      screen = SCREEN_HOME;
      enteringProfile = 1;
      enteringProfileEm = now;
    }
    return;
  }

  // Um ciclo por vez, e so quando a conta existe. O passo e barato: sem fio
  // terminado ele nao faz nada.
  sync_step((unsigned)now);
  if (enteringProfile) {
    home_update(dt, now);
    if (desc_resume_ready(profiles_active(), addons_version()) ||
        now - enteringProfileEm >= 9000u)
      enteringProfile = 0;
    return;
  }

  // A REDE DESCOBRIU PERFIS QUE O CACHE NAO TINHA: perguntar mesmo assim.
  //
  // app_start ja faz esta pergunta com o cache em disco, e e por ali que ela
  // passa em toda abertura depois da primeira. Esta segunda porta cobre o caso
  // que o cache nao cobre: a PRIMEIRA vez que a conta e usada neste aparelho
  // (ou a primeira depois de um "sair"), quando quem descobre que existem dois
  // perfis e o sync, segundos depois. Sem ela o app assumiria o perfil 1 para
  // sempre nessa primeira sessao.
  if (screen == SCREEN_HOME && !player_is_open() && !detail_is_open() &&
      profiles_needs_choose()) {
    screen = SCREEN_CHOICE_PROFILE;
    profileBefore = profiles_active();
    profile_picker_start();
    return;
  }
  // Com a Home pronta, consultar e mostrar apenas avisos de eventos atuais.
  // Os tutoriais de primeira abertura nao sao iniciados automaticamente.
  if (screen == SCREEN_HOME && homeReady && !player_is_open() && !detail_is_open()) {
    update_verify();
#ifndef NV_LIGHT
    recommend_verify();
#endif
    if (!log_is_open() && !telemetry_is_open() && !pip_intro_is_open()) {
      update_show_if_any();
      if (!update_is_open()) recommend_show_if_any();
      if (!update_is_open() && !recommend_is_open())
        schedule_notice_show_if_any();
      if (!update_is_open() && !recommend_is_open() &&
          !schedule_notice_is_open())
        notices_show_if_any();
    }
  }

  // INSTANT RESUME (Roro's pick, 2026-12-07). Focus resting on a spotlight
  // title to resume: its sources are asked in the background (source_cache.h),
  // so Resume finds them ready. Re-armed while it stays, so the list is
  // refreshed before a debrid link could expire; four rounds per title at most.
  { static char ultTarget[64]; static Uint32 ultEm; static int rounds;
    int hi = (screen == SCREEN_HOME && homeReady && !player_is_open()) ? home_hero_resumed() : -1;
    if (hi >= 0) {
      const CatItem *ci = cat_item(hi);
      char target[64] = "";
      int t = 0, e = 0;
      if (ci && !strcmp(ci->kind, "series")) {
        episodeDaResumed(hi, &t, &e);
        if (t > 0 && e > 0) snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(ci), t, e);
      } else if (ci && !strcmp(ci->kind, "movie")) {
        snprintf(target, sizeof target, "%s", cat_id_source(ci));
      }
      if (target[0] && !strncmp(target, "tt", 2)) {
        if (strcmp(target, ultTarget)) { snprintf(ultTarget, sizeof ultTarget, "%s", target); rounds = 0; ultEm = 0; }
        if (rounds < 4 && (!ultEm || now - ultEm >= SOURCE_CACHE_REFRESH_VOD_MS)) {
          source_cache_trigger_vod(target, ci->kind);
          ultEm = now ? now : 1; rounds++;
        }
        if (!addons_busy()) source_cache_advance();
      }
    } else ultTarget[0] = 0;
  }

  // NEXT EPISODE PRELOAD (end-of-episode redesign, 2026-12-07). In the last
  // minutes of an episode, its successor's sources are asked in the
  // background (source_cache.h, the same slot as the spotlight's Resume), so
  // Next episode / the countdown finds them ready instead of searching only
  // after this one ends. Re-armed while the window lasts, so a debrid link is
  // never near expiry; four rounds per episode at most.
  { static char ultNext[64]; static Uint32 nextEm; static int roundsP;
    const CatEp *px = NULL;
    const CatItem *ci = NULL;
    if (player_is_open() && !player_loading() && waitingSource == 0 &&
        !player_id_channel()[0]) {
      ci = cat_item(player_index());
      if (ci && !strcmp(ci->kind, "series")) px = player_next_episode();
    }
    if (px && player_preload_next()) {
      char target[64];
      snprintf(target, sizeof target, "%s:%d:%d", cat_id_source(ci), px->season, px->episode2);
      if (!strncmp(target, "tt", 2)) {
        if (strcmp(target, ultNext)) { snprintf(ultNext, sizeof ultNext, "%s", target); roundsP = 0; nextEm = 0; }
        if (roundsP < 4 && (!nextEm || now - nextEm >= SOURCE_CACHE_REFRESH_VOD_MS)) {
          printf("[posplay] preloading sources for %s\n", target);
          source_cache_trigger_vod(target, "series");
          nextEm = now ? now : 1; roundsP++;
        }
        if (!addons_busy()) source_cache_advance();
      }
    } else if (!player_is_open()) ultNext[0] = 0;
  }

  // NEW-EPISODE CHECK FOR THE BELL. The Agenda screen was the only thing that
  // refreshed followed series, so the bell never learned about an episode
  // unless that screen was opened. Every 30 min on the home (first 20 s after
  // it is up) rebuild the followed list and fetch stale records (> 12 h);
  // rebuild again when that fetch finishes. notices.c reads the list.
  // Since 1.5.85 the first pass starts as soon as Home is up (it fed the
  // Schedule row late: Roro scrolled down before it had filled in), and a
  // series that JOINS the list later (Continue watching arrives from Trakt
  // after startup) is fetched when it joins, not 30 min later.
  { static Uint32 ultSchedule; static int versionView = -1;
    static unsigned revView;
    if (screen == SCREEN_HOME && homeReady && !player_is_open()) {
      if (now - ultSchedule >= 30u * 60u * 1000u || versionView < 0) {
        ultSchedule = now ? now : 1u;
        versionView = schedule_version();
        schedule_start();
        schedule_build();
        revView = schedule_list_revision();
        schedule_update_consecutive();
      } else if (schedule_version() != versionView) {
        versionView = schedule_version();
        schedule_build();
      } else if (schedule_list_revision() != revView && !schedule_updating()) {
        revView = schedule_list_revision();
        schedule_update_consecutive();   // only what is missing or stale
      }
    } }

  // FOLLOWED MOVIES ARRIVING ON STREAMING (arrival.c, for the bell). Once a
  // minute on the home: movies join the list as the watchlist arrives, and
  // only the ones never checked or checked > 12 h ago go to the network.
  { static Uint32 ultArrival;
    if (screen == SCREEN_HOME && homeReady && !player_is_open() &&
        (!ultArrival || now - ultArrival >= 60u * 1000u)) {
      ultArrival = now ? now : 1u;
      arrival_update();
    } }
  arrival_step();

  // E o ciclo automatico — nunca com o player aberto: rajada de HTTP no meio
  // do video disputa CPU e rede com o decodificador.
#ifndef NV_LIGHT
  if (!player_is_open()) sync_periodic((unsigned)now);
#endif
  // "CONTINUAR ASSISTINDO" ENVELHECE (issue #66, "it's not updating"). A
  // fileira so era refeita no arranque, ao sair do player e na troca de
  // perfil; quem assiste no celular via a TV parada no que tinha de manha. A
  // cada 10 min na home, sem player e sem detalhe, so ESSA fileira e refeita
  // (desc_redo_resume: playback + historico do Trakt e progresso da
  // conta, num fio; cat_swap_resume so mexe nela). Nao e o ciclo inteiro
  // de descoberta.
  { static Uint32 ultResume;
    if (!ultResume) ultResume = now;
    if (screen == SCREEN_HOME && homeReady && !player_is_open() && !player_mini_active() &&
        !detail_is_open() && now - ultResume >= 10u * 60u * 1000u) {
      ultResume = now;
      printf("[home] 10 min on home: redoing Continue watching\n"); fflush(stdout);
      desc_redo_resume();
    } }

  // A LISTA LOCAL TEM DE SOBREVIVER A REPUBLICACAO DO CATALOGO.
  //
  // cat_set_all apaga `inList` de todo item, e a descoberta o chama
  // varias vezes por ciclo. Sem esta linha o titulo salvo aparecia por alguns
  // segundos e sumia sozinho — exatamente o defeito que account_lib_reconcile ja
  // tinha resolvido para a biblioteca da conta (a chamada dele vive em sync.c,
  // no fim do ciclo; esta precisa ser por quadro porque a lista local tambem
  // muda por acao do dono, e nao so quando o sync termina).
  saved_reconcile();

  // Durante a verificacao nao substituir a lista que os workers consultam.
  if (waitingSource != 2) addons_state();
  swapOfTitleIfRequested();
  markWatchedIfRequested();
  if (atomic_load_explicit(&profileLoad, memory_order_acquire) == 2) {
    ProfileData snapshot; int success;
    pthread_mutex_lock(&profileLock); snapshot=profilePending; success=profileSuccess; pthread_mutex_unlock(&profileLock);
    if (success) profile_set_data(&snapshot);
    else if (!trakt_active()) profile_set_state(PROFILE_STATE_DISCONNECTED,
                                                    "Trakt disconnected. Link the account to see your profile.");
    else profile_set_state(PROFILE_STATE_UNAVAILABLE,
                               "Profile unavailable. Your last summary is still safe, if there is one.");
    atomic_store_explicit(&profileLoad, 0, memory_order_release);
  }
  if (screen == SCREEN_PROFILE && profile_asked_update()) requestProfile();
  // Titulo escolhido no painel de Salvos. Ele entrega o IMDb e nao um indice:
  // a lista dele inclui titulos que NAO estao no catalogo (vieram do arquivo
  // local, ver saved_panel.c), e um indice para esses nao existe. Sem item no
  // catalogo, pede o titulo a descoberta — o mesmo caminho que profile.c e
  // social.c ja usam para um id que so eles conhecem.
  // Acoes pedidas pela central de avisos: abrir Salvos (recomendacao) ou o
  // cartao de atualizacao. O titulo (agenda) segue pelo contrato de baixo.
  if (menu_asked_notices() && !notices_is_open()) notices_open();
  { int c = notices_asked();
    if (c == NOTICES_OPEN_SAVED && !spanel_is_open()) spanel_open();
    else if (c == NOTICES_OPEN_UPDATE) update_open(); }
  if (!detail_is_open() && !player_is_open()) {
    const char *target = spanel_asked_open();
    if (!target) target = recommend_asked_open();   // mesmo contrato, outra origem
    if (!target) target = notices_asked_open();
    const char *kindTarget = NULL;
    if (!target && screen == SCREEN_SCHEDULE) {
      target = schedule_ui_asked_open();
      if (target) kindTarget = schedule_ui_asked_kind();
    }
    if (!target && openTest[0]) { target = openTest; openTest[0] = 0; }
    if (!target) target = screensaver_asked_open();   // OK on a screensaver picture
    if (target && target[0]) {
      int k = cat_index_by_imdb(target);
      if (k >= 0) openByIndex(k);
      else if (!strncmp(target, "tmdb:", 5) && kindTarget)
        desc_request_title_tmdb(atol(target + 5), kindTarget);
      else desc_request_title(target);
    }
  }

  if (screen==SCREEN_HOME) {
    CatItem person;
    if(home_asked_person_social(&person)) {
      social_open(&person);swapScreen(SCREEN_SOCIAL);
    }
  }
  if (screen == SCREEN_HOME && home_asked_schedule()) {
    swapScreen(SCREEN_SCHEDULE);
    menu_set_dest(MENU_SCHEDULE);
  }
  if (screen==SCREEN_HOME && home_asked_social()) {
    swapScreen(SCREEN_SETTINGS);menu_set_dest(MENU_SETTINGS);
  }
  // Canais continuam abrindo sua programacao a partir da Home, mesmo sem uma
  // aba independente de Guia TV na navegacao principal.
  { char gid[80] = "";
    if (screen == SCREEN_HOME && home_asked_guide(gid, sizeof gid)) {
      swapScreen(SCREEN_GUIDE);
      menu_set_dest(MENU_START);
      if (gid[0]) guide_focus_id(gid);
    } }
  // A lista de addons foi aberta DE Ajustes, entao o Back dela volta para
  // Ajustes. Cair na home aqui faria a pessoa refazer o caminho inteiro so
  // para ligar dois addons seguidos.
  if (screen == SCREEN_ADDONS && addons_ui_wants_quit()) {
    swapScreen(SCREEN_SETTINGS); menu_set_dest(MENU_SETTINGS);
    if (leftByUp && sidebar_allowed()) menu_open();
    leftByUp = 0;
  }
  if (screen == SCREEN_SETTINGS && settings_asked_addons()) {
    addons_ui_open();
    swapScreen(SCREEN_ADDONS);
  }
  if (screen == SCREEN_SETTINGS && settings_asked_plugins()) {
    addons_ui_open_plugins();
    swapScreen(SCREEN_ADDONS);
  }
  if (screen == SCREEN_SETTINGS && settings_asked_swap_profile()) {
    invalidateProfile();
    screen = SCREEN_CHOICE_PROFILE;
    profileBefore = profiles_active();
    profile_picker_start_manage();
    return;
  }
  int profileOfMenu = menu_asked_swap_profile();
  if (profileOfMenu) {
    profileBackScreen = screen;
    profileSwapByBar = 1;
    profileBefore = profiles_active();
    screen = SCREEN_CHOICE_PROFILE;
    profile_picker_start_swap_to(profileOfMenu - 1);
    return;
  }
  if (menu_asked_manage_profiles()) {
    profileSwapByBar = 0;
    profileBefore = profiles_active();
    screen = SCREEN_CHOICE_PROFILE;
    profile_picker_start_manage();
    return;
  }
  if (screen == SCREEN_SETTINGS && settings_asked_diagnostics()) {
    diagDaHome = 0;
    swapScreen(SCREEN_DIAGNOSTICS);
  }
  // O ATALHO DO TESTE DE VELOCIDADE (Ajustes › Diagnóstico, logo abaixo do
  // diagnostico): a mesma tela, ja no teste, sem apresentacao nem objetivo. O
  // pedido vai ANTES da troca porque e diagnostics_start quem o le. O Voltar
  // do resultado sai da tela, e diagDaHome = 0 devolve a Ajustes.
  if (screen == SCREEN_SETTINGS && settings_asked_speed()) {
    diagDaHome = 0;
    diagnostics_open_speed();
    swapScreen(SCREEN_DIAGNOSTICS);
  }
  // O diagnóstico nasce em Ajustes; voltar deve devolver a pessoa ao mesmo
  // ponto do menu para que ela possa conferir ou alterar o restante do perfil.
  // Aberto pelo cartao da 1.4.2 (diagDaHome), o Voltar devolve a home, de
  // onde a pessoa veio.
  if (screen == SCREEN_DIAGNOSTICS && diagnostics_wants_quit()) {
    if (diagDaHome) {
      swapScreen(SCREEN_HOME);
      menu_set_dest(MENU_START);
    } else {
      swapScreen(SCREEN_SETTINGS);
      menu_set_dest(MENU_SETTINGS);
    }
    diagDaHome = 0;
  }

  // Fora da home, o Back tem para onde voltar: a home. So nela ele fecha o app.
  if (screen != SCREEN_HOME) {
    int close_ = (screen == SCREEN_EXPLORE   && explore_wants_quit())
              || (screen == SCREEN_GUIDE       && guide_wants_quit())
              || (screen == SCREEN_SEARCH      && search_wants_quit())
              || (screen == SCREEN_DISCOVER && showcase_wants_quit())
              || (screen == SCREEN_LIBRARY && library_wants_quit())
              || (screen == SCREEN_SCHEDULE     && schedule_ui_wants_quit())
              || (screen == SCREEN_PROFILE      && profile_wants_quit())
              || (screen == SCREEN_SOCIAL      && social_wants_quit())
              || (screen == SCREEN_SETTINGS    && settings_wants_quit())
              || (screen == SCREEN_DIAGNOSTICS && diagnostics_wants_quit());
    if (close_) {
      // CIMA na borda abre a barra sobre a tela atual. Voltar segue para a Home.
      if (leftByUp && sidebar_allowed()) {
        menu_open();
      } else {
        swapScreen(SCREEN_HOME);
        menu_set_dest(MENU_START);
      }
      leftByUp = 0;
    }
  } else if (home_wants_quit()) {
    quit = 1;
  }

  if (menu_changed_dest()) {
    switch (menu_dest()) {
      case MENU_FETCH:     swapScreen(SCREEN_SEARCH);      break;
      case MENU_DISCOVER: swapScreen(SCREEN_DISCOVER); break;
      case MENU_LIBRARY: swapScreen(SCREEN_LIBRARY); break;
      case MENU_SCHEDULE:     swapScreen(SCREEN_SCHEDULE);     break;
      case MENU_SETTINGS:    swapScreen(SCREEN_SETTINGS);    break;
      default:              swapScreen(SCREEN_HOME);       break;
    }
  }
  // Pedidos de abrir um titulo, vindos de qualquer tela.
  if (!detail_is_open() && !player_is_open()) {
    int idx = -1;
    HomeItem it;
    if (screen == SCREEN_HOME && home_asked_open()) {
      if (home_item_focused(&it)) openTitle(&it);
    } else if (screen == SCREEN_EXPLORE && explore_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_HOME && home_asked_play()) {
      // OK no card da retomada com "OK no card" = Retomar (issue #93): abre a
      // pagina do titulo E pede reproducao no mesmo passe. A pagina fica
      // aberta por baixo — Voltar do player cai nela, como o dono espera.
      if (home_item_focused(&it)) {
        // O episodio a tocar e o que o CARD mostrava, nao o que o detalhe
        // adivinharia: para serie o card pode anunciar o PROXIMO episodio
        // (resume_draw troca T/E pelo next_to_item quando o semeado
        // ja terminou), e episodeTarget chegaria a outro numero — ou a nenhum,
        // porque a lista de episodios ainda nao chegou da rede.
        cwPlayT = cwPlayE = 0;
        episodeDaResumed(it.idx_, &cwPlayT, &cwPlayE);
        openTitle(&it);
        detail_request_play();
      }
    } else if (screen == SCREEN_SEARCH && search_asked_open(&idx)) {
      // A busca pode receber outra fileira do addon entre o OK e este quadro.
      // O indice pedido e a escolha do usuario; o HomeItem do ultimo desenho
      // serve apenas para animar a transicao quando ainda e o mesmo titulo.
      if (search_item_focused(&it) && it.idx_ == idx) {
        const CatItem *c = cat_item(idx);
        if (c) {
          // Um novo lote remoto pode ter trocado o bloco do catalogo desde o
          // desenho. Reaproveitar o retangulo, mas ler arte/textos atuais.
          it.art_img = c->backdrop[0] ? c->backdrop : c->poster;
          it.title_text = c->title_text;
          it.genre_name = c->genre_name;
          it.meta = c->meta;
          openTitle(&it);
        } else openByIndex(idx);
      } else openByIndex(idx);
    } else if (screen == SCREEN_DISCOVER && showcase_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_LIBRARY && library_asked_open(&idx)) {
      openByIndex(idx);
    } else if (screen == SCREEN_PROFILE) {
      ProfileHighlight p;
      if (profile_item_selected(&p) && p.id[0]) {
        idx = cat_index_by_imdb(p.id);
        if (idx >= 0) openByIndex(idx); else desc_request_title(p.id);
      }
    } else if (screen == SCREEN_SOCIAL) {
      SocialItemSelected s;
      if (social_item_selected(&s) && s.imdb[0]) {
        idx=cat_index_by_imdb(s.imdb);
        if(idx>=0)openByIndex(idx); else desc_request_title(s.imdb);
      }
    }
  }

  // Botoes do detalhe: quem sabe que existe player e biblioteca e o roteador,
  // nao a tela de detalhe.
  if (detail_is_open()) {
    // Reproduzir sem escolher = modo automatico: a regra do stream_auto
    // (MP4 4K Dolby Vision primeiro, senao o primeiro da lista) decide sozinha.
    // Sem lista, o player abre sem video em vez de nao abrir — a tela dizendo
    // que nao ha fonte e melhor que um botao que parece nao responder.
    // Ao abrir um titulo, perguntar as fontes JA — a busca leva segundos e
    // esperar o usuario apertar Reproduzir para so entao comecar faria a
    // primeira reproducao parecer travada.
    // O gatilho e o ID, nao o indice do titulo. Com o indice, mudar de EPISODIO
    // nao repetia a busca e a lista continuava a do episodio anterior — meia
    // correcao seria pior que nenhuma, porque a tela mostraria fontes de um
    // episodio com o nome de outro.
    // E DE NOVO QUANDO A LISTA DE ADDONS MUDA. Medido na C9 (20/09/2026): o
    // titulo aberto 3 s depois do arranque consultava os 4 addons do pacote
    // ("total 0"), a lista da conta chegava aos 5 s com 12, e ninguem repetia
    // a consulta — a folha de fontes ficava vazia ate trocar de titulo.
    { static char lastTarget[32] = "";
      static unsigned lastVersion = 0, lastVersionPlugins = 0;
      int i = detail_index();
      const CatItem *ci = cat_item(i);
      char target[32];
      idOfTarget(ci, target, sizeof target);
      if (!player_is_open() && waitingSource != 2 && ci && ci->imdb[0] &&
          (strcmp(target, lastTarget) || (detail_is_open() &&
            (lastVersion != addons_version() || lastVersionPlugins != plugins_version())))) {
        if (!strcmp(target, lastTarget)) printf("[addons] list changed: redoing the source search for %s\n", target);
        snprintf(lastTarget, sizeof lastTarget, "%s", target);
        lastVersion = addons_version();
        lastVersionPlugins = plugins_version();
        { stream_set_target(target); addons_fetch(target, ci->kind); }
        // Episodios do titulo aberto, na temporada onde o dono parou. Sai da
        // rede na hora: guardar a lista de episodios de 40 titulos no pacote
        // envelhecia a cada temporada nova.
        // No FILME o mesmo fio busca o /meta/movie quando o catalogo ainda nao
        // tem elenco: e de la que saem atores, direcao e generos da pagina.
        // Tipo incerto ("anime" do AIOMetadata) tambem: e o /meta que diz se
        // e serie, mesmo quando o catalogo ja trouxe elenco.
        if (!strcmp(ci->kind, "series") || strcmp(ci->kind, "movie") ||
            ci->nCast == 0)
          desc_episodes(i, series_alias_monster_card_season(ci) ? 1 :
                            ci->seasonSource);
        // Legendas do OpenSubtitles junto: sao dezenas por titulo e a busca
        // leva segundos. Pedir so quando o dono abre a folha de faixas faria
        // ele esperar de olho numa lista vazia.
        addons_fetch_subtitles(target, ci->kind);
      } }
    // "Assistir do comeco" (issue #46) segue o MESMO caminho do primario; a
    // unica diferenca e a trava de retomada, armada depois de o episodio ficar
    // definitivo — player_of_start sobrevive as re-chamadas tardias de
    // player_set_episode.
    int ofStart = detail_asked_of_start();
    if ((detail_asked_play() || ofStart) && waitingSource != 2) {
      // A tela abre JA, no estado "abrindo fonte", e a escolha acontece depois.
      // Escolher antes deixaria o botao sem resposta por segundos, e escolher
      // sem verificar entregava o video de aviso do debrid — que toca normal e
      // por isso passa por sucesso.
      const CatItem *ci = cat_item(detail_index());
      clearSourceVOD();
      player_open(detail_index(), NULL);
      episodeOfDetail();
      // CW direto (issue #93): o episodio que o card anunciava vale sobre o
      // que episodeTarget resolveu — ele e a unica copia fiel do "T/E do card"
      // quando a lista de episodios ainda esta a caminho.
      if (cwPlayT > 0 && cwPlayE > 0) {
        player_set_episode(cwPlayT, cwPlayE);
        cwPlayT = cwPlayE = 0;
      }
      if (ofStart) player_of_start();
      // O episodio so fica definitivo DEPOIS de abrir o player. Refaça sempre
      // o pedido de legenda nesse ponto; a busca de prefetch pode ter comecado
      // no episodio anteriormente focado e o worker agora troca para o pedido
      // mais recente sem publicar resultados velhos.
      if (ci && ci->imdb[0]) {
        char targetSub[64]; targetPlayer(targetSub, sizeof targetSub);
        addons_fetch_subtitles(targetSub, ci->kind);
      }
      // RENOVA POR IDADE **E POR DONO** (issue #101).
      //
      // O alvo tambem mudou: era idOfTarget(), o episodio EM FOCO na pagina, e
      // quem toca nem sempre e ele — "Retomar" e o card de Continuar assistindo
      // abrem outro episodio (cwTocar/episodeOfDetail, logo acima), e a busca
      // saia para um id diferente do que ia reproduzir. targetPlayer le o
      // episodio ja definitivo, depois de player_open.
      //
      // E a condicao deixou de ser so o relogio: a lista podia ter 3 s de vida
      // e ser do episodio anterior, e ai nada a refazia. Idade cobre o link
      // assinado que expira; o dono cobre o episodio errado. Sao duas coisas.
      { char targetP[64]; targetPlayer(targetP, sizeof targetP);
        if (ci && ci->imdb[0] && targetP[0] &&
            (stream_age_ms() > NV_LINK_VALID_MS || !stream_list_of_target(targetP))) {
          printf("source: list from %ums%s, renewing (%s)\n",
                 (unsigned)stream_age_ms(),
                 stream_list_of_target(targetP) ? "" : " and for another target", targetP);
          stream_set_target(targetP);
          addons_fetch(targetP, ci->kind);
        } }
      waitingSource = 1;
    }
    if (detail_asked_mark()) {
      // Alterna no Trakt E no espelho local. O estado de partida vem de
      // ci->inList, que a descoberta preencheu com a watchlist de verdade;
      // sem ele o botao adicionava de novo um titulo que ja estava la.
      int i = detail_index();
      const CatItem *c = cat_item(i);
      // A INTENCAO E CAPTURADA ANTES DE QUALQUER ESCRITA, e as tres escritas
      // usam o MESMO valor. Antes cada linha relia `c->inList`, e a segunda
      // ja lia o campo que a primeira tinha mudado — o "+" mandava ao Trakt o
      // oposto do que gravava no espelho local sempre que a ordem mudasse. E a
      // mesma disciplina que ctxmenu.c ja aplica (e que o teste de contrato
      // cobra la).
      int enter = c ? !c->inList : 0;
      library_toggle_list(i);
      // LOCAL SEMPRE, e primeiro. E o unico destino que sobrevive ao
      // fechamento do app sem depender de conta nenhuma; ver saved.h. Sem
      // isto, quem nao tem Trakt vinculado apertava "+" e nao guardava nada.
      if (c) saved_set(c, enter);
      // O TRAKT SO SE A PESSOA PEDIU. A escolha vem do explicador de primeira
      // vez e continua em Ajustes › Interface e conta ("Onde o + salva"). O
      // padrao e ligado, entao para quem ja usava o app nada muda.
      if (c && c->imdb[0] && settings_saved_no_trakt())
        trakt_watchlist(c->imdb, enter);
      // O SIMKL, pelo mesmo criterio (issue #110). Sem vinculo nao sai nada e o
      // log diz — a Biblioteca e o painel de Salvos dizem "Vincule o Simkl em
      // Ajustes" (simkl.h), e o titulo ficou na lista desta TV de qualquer jeito.
      if (c && c->imdb[0] && settings_saved_no_simkl()) {
        if (!simkl_active()) printf("[simkl] + no link: only in this TV's list\n");
        else simkl_list_kind(c->imdb, c->kind, enter);
      }
      if (c) cat_set_in_list(i, enter);
    }
    if (detail_asked_sources()) {
      // A lembrada e localizada ANTES de abrir, para a folha ja desenhar a
      // marca no primeiro quadro. E so uma varredura da lista em memoria.
      char base[24];
      idBaseOfTitle(base, sizeof base);
      stream_prefer(base[0] ? source_pref_choose(base) : -1);
      openSourcesOfTitle();
    }
  }
  // Escolher uma fonte na folha inicia a reproducao DELA. Trocar de fonte com o
  // player ja aberto tambem vale: fecha a sessao atual e abre na nova, senao
  // duas ficariam presas no mesmo pipeline.
  // A busca disparada por Reproduzir terminou: agora VERIFICA as fontes, em
  // ordem, ate achar uma que leve ao arquivo — e so entao liga o video.
  if (waitingSource == 1 &&
      (addons_state() != ADD_FETCHING || stream_n() > 0)) {
    unsigned gen = newGenSource();
    waitingSource = 2;
    sourceRequestGen = gen;
    clearSourcePending();
    sourceChosen = -2;
    if (player_id_channel()[0]) {
      // Canal: a playlist de cada candidata e conferida em paralelo (custa
      // meio segundo por fonte morta) e entra a primeira VIVA, na ordem do
      // addon. Sem isto entrava a primeira da lista sem conferir, e cada morta
      // custava os 12 s do watchdog abaixo — medido: 12, 24, 36, 48, 60 s num
      // canal com seis mortas, quase dois minutos ate tocar.
      //
      // Nenhuma viva NAO e motivo para desistir: pode ter sido lentidao de
      // rede, e a primeira da lista com o watchdog de sempre e melhor que uma
      // tela de erro. Por isso o fallback.
      if (xtream_e_id(player_id_channel())) {
        sourceChosen = resolveChannelXtream();
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      } else if (stalker_e_id(player_id_channel())) {
        // UMA fonte, e ela acabou de nascer: nao ha lista para conferir nem
        // ranking para aplicar. O create_link bloqueia centenas de ms, entao
        // captura o id e deixa a rede fora do fio de desenho. Sem `return` de
        // proposito — quem liga o video e o bloco abaixo, o mesmo dos outros
        // caminhos.
        if (requestSourceJob(FJOB_STALKER, gen, player_id_channel(), 0) < 0)
          sourceChosen = -1;
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      } else {
        int r = requestSourceJob(FJOB_CHANNEL, gen, NULL, 0);
        if (r < 0) sourceChosen = stream_auto();
        channelSourceDeadline = CHANNEL_SOURCE_DEADLINE_MS;
      }
      channelSourceSince = SDL_GetTicks();
    } else {
      // A FONTE LEMBRADA DESTE TITULO ENTRA NA FRENTE DA FILA (issues #56/#57).
      //
      // AQUI e nao no botao: a lista so existe depois de os addons
      // responderem, e este e o unico ponto por onde passam TODOS os caminhos
      // que pedem fonte — Reproduzir/Retomar do detalhe, "assistir do comeco",
      // trocar de episodio na folha, e o proximo episodio automatico. Um so
      // lugar e o que impede a correcao de valer em tres telas e faltar na
      // quarta.
      //
      // Nada lembrado devolve -1, stream_prefer(-1) desliga, e a verificacao
      // roda exatamente como rodava antes. Quem nunca abriu a folha de fontes
      // nao ve diferenca nenhuma.
      char base[24];
      int remembered;
      idBaseOfTitle(base, sizeof base);
      remembered = base[0] ? source_pref_choose(base) : -1;
      stream_prefer(remembered);
      // QUEM ESCOLHE E A PESSOA, quando ela pediu isso em Ajustes.
      //
      // A folha abre AQUI e nao no botao pelo mesmo motivo que a fonte
      // lembrada e aplicada aqui: antes desta linha a lista nao existe — os
      // addons acabaram de responder. Abrir no botao mostraria uma folha
      // vazia.
      //
      // O ramo do canal fica de fora de proposito (ele esta no `if` acima):
      // uma folha entre um zap e outro e o oposto do que se quer de TV ao
      // vivo, e la a escolha ja e feita pela playlist que responde.
      //
      // ISSUE #62: COM "ESCOLHER A FONTE AO REPRODUZIR" LIGADO, "RETOMAR"
      // ABRIA A FOLHA DE NOVO. A pessoa ja tinha escolhido a fonte deste
      // titulo na folha — e a escolha esta guardada (fontepref) e presente na
      // lista de agora. Perguntar de novo e o que o relator chamou de "o bug
      // antigo": o ajuste quer que a PESSOA escolha, e ela escolheu. So
      // pergunta quando nao ha escolha lembrada que sirva para esta lista;
      // trocar de fonte continua a um hold de distancia (menu do episodio,
      // hold no botao primario).
      if (settings_source_manual() && stream_n() > 0 && remembered < 0) {
        waitingSource = 0;
        sheetToPlay = 1;
        openSourcesOfTitle();
      } else if (requestSourceJob(FJOB_ADDON, gen, NULL, 0) < 0) {
        waitingSource = 0; player_error_source();
      }
    }
  }
  if (waitingSource == 2 && sourceChosen != -2) {
    const Stream *s = sourceChosen >= 0 ? stream_item(sourceChosen) : NULL;
    waitingSource = 0;
    printf("auto (verified): %s\n", s ? s->label2 : "(no source works)");
    // A afirmacao de HDR/DV vai ANTES do tocar: e ela que o bind do ACB
    // descreve ao tv.display. Sem isto o C9 exibe tudo mapeado em SDR.
    if (s) video_set_dv(s->dolbyVision);
    if (s) video_set_headers(s->headers);
    // Anuncia o CONTENTOR pelo mesmo caminho: e o que dispensa a sonda de
    // Matroska num arquivo que nunca teria um cabecalho desses.
    if (s) video_set_mp4(s->mp4 || strstr(s->url, ".mp4") != NULL);
    milestone(s ? "fonte escolhida" : "nenhuma fonte serve");
    // Nenhuma fonte e um debrid recusou a CONTA (403 de plano/limite, registro
    // 1541): diz qual no log, que e onde se separa "o addon nao tinha" de "o
    // TorBox nao deixou". Ver debrid_refuses em debrid.h.
    if (!s) { char rec[64];
      if (debrid_refuses(rec, sizeof rec)) printf("[source] debrid refused (%s)\n", rec); }
    // PiP conta como sessao viva: o zap dentro da miniatura depende desta
    // fonte chegar — com a guarda antiga ela seria descartada.
    if ((player_is_open() || player_mini_active()) && !player_wants_quit()) {
      stream_set_current(sourceChosen);
      if (s) {
        player_set_source(s->url);
        // Tocou por outra fonte, mas um servico de debrid ficou de fora por
        // conta sem plano: diz uma vez por sessao, sem bloquear nada.
        { int new_one = debrid_no_plan_new();
          if (new_one) player_toast(i18n(debrid_no_plan_phrase(new_one)), 7000); }
        if (!player_id_channel()[0]) {
          sourceVODAuto = 1;
          sourceVODAttempts++;
          sourceVODSince = SDL_GetTicks();
        }
        // Armado so em sessao de canal: o indice passa a responder ao
        // watchdog de fonte morta ate a lista acabar ou o canal trocar.
        if (player_id_channel()[0]) { channelSourceIdx = sourceChosen; channelSourceSince = SDL_GetTicks(); }
      }
      // "PRIMEIRA DA LISTA" CONFERE UMA SO (issue #130), entao a conferencia
      // que falha conta como uma tentativa do mesmo orcamento da reproducao
      // que trava: a proxima da lista so e conferida se ainda cabe em "Outra
      // fonte se falhar". No modo "Melhor fonte" a conferencia ja percorreu a
      // fila dela, e aqui e erro como sempre foi.
      else if (!player_id_channel()[0] && settings_source_first() &&
               ++sourceVODAttempts < VOD_SOURCE_MAX_ATTEMPTS &&
               stream_auto() >= 0) {
        printf("[source] first in the list didn't work; checking the next one (%d/%d)\n",
               sourceVODAttempts + 1, VOD_SOURCE_MAX_ATTEMPTS);
        (void)requestNextSourceVOD();
      }
      else { clearSourceVOD(); errorNoSource(); }
    }
  }

  // Fonte de canal que nao abre (upstream morto no proxy) nao pode deixar o
  // dono olhando "carregando" para sempre: passa o prazo ou a fonte falhou,
  // entra a proxima na ORDEM DO ADDON — a ordem dele e o ranking dele.
  // Vale no PiP tambem: a miniatura com a fonte morta tenta a proxima.
  // O CARTAO DE ERRO SAI SE O VIDEO VOLTOU A ANDAR — e isto roda TODO quadro
  // com o player aberto, FORA do watchdog de canal abaixo.
  //
  // A primeira versao deste conserto (41962e1) morava dentro do watchdog, que
  // so roda enquanto channelSourceIdx >= 0. Com uma fonte so, o watchdog declara
  // morta, mostra o erro, poe channelSourceIdx = -1 e SAI DO LACO — e o conserto
  // saia junto. MEDIDO na C9 em 18/09 com o dono no controle: loadCompleted em
  // 596 s, primeiro buffer em 622 s (26 s depois), "voltou a entregar" = 0
  // vezes no log, cartao na tela com audio e currentTime andando por tras.
  //
  // Agora a condicao e so "o player esta aberto, marcou erro, e o pipeline
  // esta entregando". Quem entrega desmente o cartao, seja canal ou filme.
  //
  // E O VIDEO TEM DE SER DESTA SESSAO. MEDIDO no registro 1518 (webOS 1.4.0):
  // a busca terminou em "nenhuma fonte serve" — nenhum video aberto — e no
  // mesmo quadro o cartao saiu com "buffer 5596.0s". O buffer era do pipeline
  // compartilhado (o trailer HLS do detalhe acabara de tocar), nao de fonte
  // nenhuma do player. Sem player_has_video() a pessoa ficava numa tela preta
  // sem erro e sem fonte.
  if ((player_is_open() || player_mini_active()) && player_source_failed() &&
      player_has_video() && video_buffer_end() > 0.5 && !video_failed()) {
    printf("[player] the source is delivering again (buffer %.1fs): clearing the error from the screen\n",
           video_buffer_end());
    fflush(stdout);
    player_clear_error_source();
    channelSourceSince = SDL_GetTicks();
  }
  if (channelSourceIdx >= 0 && (player_is_open() || player_mini_active()) &&
      !player_wants_quit() && player_id_channel()[0]) {
    // TRAVOU DEPOIS DE ABRIR conta como morta, e sem isto nao contava.
    //
    // O prazo acima so corre enquanto player_loading(), que e
    // `waitingSource || (withVideo && !video_ready())` — depois do
    // loadCompleted ele e 0 e o ramo do prazo morre junto. Uma fonte que abre
    // e para de entregar no meio (upstream caindo, link de canal que expira)
    // nao dispara `paused` nem erro: fica imagem congelada com video_failed()
    // em 0 para sempre, e o watchdog olhava para o outro lado.
    //
    // video_buffering_ms() e o par bufferingStart/bufferingEnd do uMS, que o
    // video.c ja recebia e so registrava em marco.
    // ABRIR DEVAGAR NAO E MORRER. MEDIDO na C9 em 18/09 (Meu Futebol, HLS ao
    // vivo a 5,8 Mbps): o pipeline encheu 39 s de buffer em ~10 s e SO ENTAO
    // ficou mais 10 s parado antes do primeiro quadro — 20 s da fonte
    // escolhida ate "hdr do pipeline". O prazo de 12 s declarava a fonte
    // morta, mostrava o cartao de erro, e o conserto "voltou a entregar"
    // tirava o cartao logo depois: erro na tela para uma fonte que estava
    // baixando o tempo inteiro. Buffer que ENCHE e prova de vida; o prazo
    // curto so vale enquanto nada chegou. Com dados e sem quadro, vale o teto
    // longo — o uMS que engole 39 s e nao toca em 45 s esta mesmo travado.
    Uint32 since = SDL_GetTicks() - channelSourceSince;
    int dead = player_source_failed() || video_failed() ||
        (player_loading() && since > channelSourceDeadline && video_buffer_end() <= 0.5) ||
        (player_loading() && since > CHANNEL_OPENS_CEILING_MS) ||
        video_buffering_ms() > CHANNEL_LOCK_MS;
    if (dead) {
      int next = stream_channel_next(channelSourceIdx);
      const Stream *s;
      // PORTAL STALKER: nao existe "proxima fonte" — cada canal tem uma so, e
      // o que morre nao e o canal, e o LINK, que vale minutos. Avancar o indice
      // aqui cairia direto no ramo de desistir, entao o conserto e pedir um
      // link novo para o MESMO canal.
      //
      // Com teto: `stalkerAttempts` impede que um portal fora do ar vire um
      // laco de create_link a cada 12 s para sempre. O teto zera quando o canal
      // troca (channelSourceIdx = -1 em playChannel).
      if (stalker_e_id(player_id_channel())) {
        if (stalkerRenewing) return;
        if (stalkerAttempts < CHANNEL_STALKER_ATTEMPTS) {
          unsigned gen = newGenSource();
          sourceRequestGen = gen;
          sourceChosen = -2;
          stalkerRenewing = 1;
          if (requestSourceJob(FJOB_STALKER, gen, player_id_channel(), 1) >= 0) {
          // A resposta e aplicada no bloco acima depois do join. Enquanto
          // isso, o watchdog nao dispara outro pedido em paralelo.
          channelSourceIdx = -2;
          channelSourceSince = SDL_GetTicks();
          printf("[stalker] channel link expired; renewing (%d/%d)\n",
                 stalkerAttempts + 1, CHANNEL_STALKER_ATTEMPTS);
          return;
          }
          stalkerRenewing = 0;
        }
        {
          channelSourceIdx = -1;
          if (player_mini_active()) player_close_mini();
          else player_error_source();
        }
        return;
      }
      // A MESMA URL DE NOVO NAO E "PROXIMA". MEDIDO na C9 em 19/09 (Fenix TV,
      // canal com 4 fontes, duas com a mesma url de proxy): a fonte travou
      // por 12 s a 600 kbps, o watchdog declarou morta e a "proxima" era a
      // mesma url — recarregou o mesmo fluxo lento e travou de novo. Pula as
      // repetidas; a lista continua na ordem do addon.
      while (next >= 0 && next < stream_n()) {
        const Stream *cand = stream_item(next), *current = stream_item(channelSourceIdx);
        if (!cand || !current || strcmp(cand->url, current->url) != 0) break;
        next = stream_channel_next(next);
      }
      s = (next >= 0 && next < stream_n()) ? stream_item(next) : NULL;
      if (s) {
        printf("[guide] source %d didn't open; trying %d\n", channelSourceIdx, next);
        milestone("canal: fonte morta, proxima");
        stream_set_current(next);
        channelSourceIdx = next; channelSourceSince = SDL_GetTicks();
        // Prazo pela classe da PROXIMA, nao por "a lista ja falhou uma vez":
        // com todas mudas o curto matava a 4K que abre em 11,8 s (25/09).
        channelSourceDeadline = stream_channel_deadline_long(next)
                            ? CHANNEL_SOURCE_DEADLINE_MS : CHANNEL_SOURCE_DEADLINE_CHANGES_MS;
        player_set_source(s->url);
      } else {
        channelSourceIdx = -1;
        // Sem mais fonte na lista: na tela cheia vira o erro de sempre; no
        // PiP a miniatura morre quieta em vez de prender um quadro morto.
        if (player_mini_active()) player_close_mini();
        else player_error_source();
      }
    }
  }

  tryNextSourceVOD();
  processTorrentJob();

  // OK ON THE ERROR CARD (1.6.22): the source that failed leaves the
  // automatic queue and the next best one plays through the sheet's path.
  if (waitingSource != 2 && player_asked_next_source()) {
    int currentF = stream_current(), nx;
    if (currentF >= 0) stream_auto_delete(currentF);
    nx = stream_auto();
    if (nx >= 0 && nx != currentF) stream_sheet_force(nx);
    else {
      char base[24];
      idBaseOfTitle(base, sizeof base);
      stream_prefer(base[0] ? source_pref_choose(base) : -1);
      openSourcesOfTitle();
    }
  }
  int source2;
  if (waitingSource != 2 && stream_sheet_chose(&source2)) {
    const Stream *s = stream_item(source2);
    sheetToPlay = 0;
    printf("chosen source: %s\n", s ? s->label2 : "?");
    // GUARDAR A ESCOLHA, e SO a manual. O que o automatico escolhe nao vira
    // preferencia: quem nunca abriu esta folha continua com a regra da
    // pontuacao para sempre, que e a condicao de nao quebrar o app de quem
    // nunca escolheu nada.
    if (s) {
      char base[24];
      idBaseOfTitle(base, sizeof base);
      if (base[0]) source_pref_store(base, s);
      // A MARCA DA FOLHA SEGUE A ESCOLHA NOVA. Sem esta linha, reabrir a folha
      // logo depois de trocar de fonte mostraria "Sua escolha anterior" na
      // fonte antiga — a tela contradizendo o que a pessoa acabou de fazer.
      stream_prefer(source2);
    }
    if (s) video_set_dv(s->dolbyVision);
    if (s) video_set_headers(s->headers);
    if (s) {
      waitingSource=0;
      clearSourceVOD();
      int title_text=player_is_open()?player_index():detail_index(), t=0,e=0;
      if (player_is_open()) { player_episode_current(&t,&e); player_end(); }
      else detail_ep_focus(&t,&e);
      player_open(title_text,NULL);
      player_set_episode(t,e);
      stream_set_current(source2);
      // Qualquer escolha nova invalida a resposta de um torrent anterior.
      torrentSession++;
      if (!s->url[0] && s->infoHash[0]) {
        requestTorrentChosen(source2);
      } else {
        player_set_source(s->url);
        // FONTE QUE O ADDON MARCA COMO FORA DE CACHE ("⏳", "[TB download]"):
        // tocar o link e o que manda o servico baixar, e o que o addon devolve
        // enquanto baixa e um clipe de aviso de ~8 s (registros 1136, 2191,
        // 2501). O clipe fecha o player sem nada na tela; o aviso diz o que
        // esta acontecendo e o que fazer.
        if (s->outsideCache)
          player_toast(i18n("Source not cached: the debrid service starts downloading it. If a short notice plays, try again in a few minutes."), 9000);
      }
      // Escolha manual num canal tambem entra no watchdog: fonte viva escolhida
      // a dedo pode morrer igual.
      if (player_id_channel()[0]) { channelSourceIdx = source2; channelSourceSince = SDL_GetTicks(); }
    }
  }
  if (waitingSource != 2 && player_asked_sources()) {
    char base[24];
    idBaseOfTitle(base, sizeof base);
    stream_prefer(base[0] ? source_pref_choose(base) : -1);
    openSourcesOfTitle();
  }

  // CANAL ESCOLHIDO NO GUIA — tela cheia ou faixa, mesma acao: toca direto.
  { CatItem it;
    if (waitingSource != 2 && guide_asked_channel(&it)) playChannel(&it); }
  // O PREVIEW DO GUIA e uma sessao "mini no guia" do player: mesma busca de
  // fonte, mesmo watchdog, e o OK nele depois so faz a janela crescer.
  { CatItem it;
    if (waitingSource != 2 && guide_asked_preview(&it)) {
      float x, y, w, h;
      guide_preview_rect(&x, &y, &w, &h);
      player_mini_no_guide(x, y, w, h);
      player_keep_mini();
      playChannel(&it);
    } }
  if (guide_asked_stop_preview() && player_mini_no_guide_active()) player_close_mini();
  // OK no canal que ja toca no preview: tela cheia crescendo, SEM carregar.
  if (guide_asked_restore() && player_mini_no_guide_active()) {
    player_restore();
    printf("[guide] preview -> fullscreen in the same stream\n");
    fflush(stdout);
  }
  // Azul na faixa do mini guia: o guia completo, com o canal no preview.
  if (guide_asked_guide_full() && player_is_open() && player_id_channel()[0]) guideWithChannelNoAr();
  // Sessao do preview sem guia na tela (saiu por um caminho que nao passou
  // pelo quit() do guia): nao fica tocando escondida.
  if (player_mini_no_guide_active() && !player_window_animating(NULL, NULL, NULL, NULL) &&
      (screen != SCREEN_GUIDE || !guide_is_open()))
    player_close_mini();

  // CH+/- COM CANAL NO AR: zap na ordem do guia. A lista pode ainda nao ter
  // sido carregada (guia nunca aberto nesta sessao): a primeira tecla dispara
  // a carga e nao troca nada, a seguinte ja zapeia.
  { int dir = player_asked_zap();
    if (dir && player_is_open() && waitingSource != 2) {
      const char *id = player_id_channel();
      CatItem it;
      if (id[0] && guide_zap(id, dir, &it)) playChannel(&it);
      else guide_load();
    } }

  // BAIXO/AZUL COM CANAL NO AR: o overlay do guia abre focado no canal que
  // esta tocando. player_id_channel e o id congelado na abertura — o indice no
  // catalogo pode ja ter sido remapeado por uma republicacao da descoberta.
  if (player_asked_guide() && player_is_open()) {
    const char *id = player_id_channel();
    guide_overlay_open();
    if (id[0]) guide_focus_id(id);
  }
  if (waitingSource != 2 && stream_sheet_reload()) {
    if (player_is_open()) fetchToPlayer();
    else {
      const CatItem *ci=cat_item(detail_index()); char id[64];
      idOfTarget(ci,id,sizeof id);
      if (ci) { stream_set_target(id); addons_fetch(id,ci->kind); }
    }
  }
  { int t,e;
    if (waitingSource != 2 && episodes_chose(&t,&e) && player_is_open()) {
      int title_text=player_index();
      player_end(); player_open(title_text,NULL);
      player_set_episode(t,e);
      milestone("buscando fontes"); fetchToPlayer(); waitingSource=1;
    }
  }
  { int t,e;
    if (waitingSource != 2 && player_asked_next(&t,&e) && player_is_open()) {
      int title_text=player_index();
      player_end(); player_open(title_text,NULL); player_set_episode(t,e);
      cat_point_episode(title_text, t, e);   // same as the Up Next path below
      milestone("proximo episodio: buscando fontes"); fetchToPlayer(); waitingSource=1;
    }
  }
  episodes_update(dt);
  // O player devolve 1 para a coluna de audio e 2 para a de legenda.
  { int q = player_asked_tracks();
    if (q) tracks_open_em(q == 2 ? 1 : 0); }
  tracks_update(dt, now);
  stream_sheet_update(dt, now);
  // FOLHA FECHADA SEM ESCOLHER, com o player esperando por ela. Voltar na
  // folha e "desisti", nao "tente sozinho": abrir a fonte que a pessoa acabou
  // de recusar seria contradizer o gesto.
  //
  // Roro (2026-12-06): it used to land in the player with "Could not open the
  // source", an error for something nobody tried. BACK means "never mind", so
  // close the empty player and return to the screen underneath (the title
  // page, or wherever Play was pressed). Nothing played, so nothing is saved.
  if (sheetToPlay && !stream_sheet_is_open()) {
    sheetToPlay = 0;
    waitingSource = 0;
    if (player_is_open()) {
      printf("[sources] sheet closed without a pick: leaving the player\n");
      player_end();
    }
  }

  // SAIR DO PLAYER PODE PRECISAR REFAZER "CONTINUAR ASSISTINDO".
  //
  // Relato: "assisto um filme ou episodio, saio do player, e o titulo so
  // aparece em Continuar assistindo depois de fechar e reabrir o app".
  // Certissimo: o progresso e gravado na hora, mas a FILEIRA e montada durante
  // a descoberta (montarContinuar), e nada a refazia ao sair.
  //
  // POR QUE desc_repeat() E NAO UMA REMONTAGEM BARATA, que era o meu primeiro
  // reflexo: montarContinuar chama a rede (trakt_resume, trakt_decorate_batch)
  // e usa buffers `static` do fio de descoberta — chama-la daqui seria I/O
  // bloqueante no fio de desenho E corrida com aquele fio. desc_repeat() ja e
  // a resposta da casa para "esta fileira precisa ser refeita": settings.c a usa
  // quando a FONTE do Continuar assistindo muda, que e o mesmo problema.
  //
  // SO QUANDO O TITULO NAO ESTA LA. Continuar algo que ja esta na fileira e o
  // caso comum, e ali nada mudou de lugar — pagar um ciclo inteiro (~20 s nesta
  // TV) a cada saida do player seria cobrar do comum o preco do raro.
  // VOLTAR NUM CANAL ABERTO PELO GUIA: o video encolhe para o preview do guia,
  // na hora (sem esperar o fade da interface do player) e sem recarregar. O
  // PiP de canto ficou para os canais abertos fora do guia.
  if (player_wants_quit() && player_minimizable() && screen == SCREEN_GUIDE && guide_is_open())
    guideWithChannelNoAr();
  if (player_wants_quit() && !player_is_open()) {
    if (player_minimizable()) {
      // CANAL AO VIVO sai para PiP: o fluxo fica num canto da tela em vez de
      // morrer. O caminho de baixo e o dos filmes/series — progresso a
      // gravar e nada para continuar no canto.
      //
      // A PRIMEIRA vez pergunta: a miniatura ja abre atras do cartao, e a
      // pessoa decide vendo a coisa funcionando — "continuar no canto" ou
      // "fechar o video". A escolha fica gravada (pip_intro.c).
      int d = pip_intro_decision();
      if (d < 0) { player_minimize(); pip_intro_open(); }
      else if (d) player_minimize();
      else player_end();
    } else {
    int idx = player_index();
    const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
    int inRow = 0;
    if (ci && ci->imdb[0]) {
      int r;
      for (r = 0; r < cat_n_rows() && !inRow; r++) {
        const CatRow *f = cat_row(r);
        if (!f || strcmp(f->key2, "continue_watching")) continue;
        { int k;
          for (k = 0; k < f->n; k++) {
            const CatItem *it = cat_item(f->ini + k);
            if (it && !strcmp(it->imdb, ci->imdb)) { inRow = 1; break; }
          } }
      }
      if (!inRow) {
        printf("[home] %s wasn't in Continue watching: redoing\n",
               ci->imdb);
        fflush(stdout);
        desc_repeat();
      }
    }
    player_end();
    }
  }

  cw_service_pump(!player_is_open() && !detail_is_open());
  trakt_watched_pump();
  player_update(dt, now);
  detail_update(dt, now);
  menu_update(dt, now);
  // A pagina de titulo saiu por CIMA; a barra entra quando a mola de saida
  // terminou e a tela de baixo voltou a ser dona do foco.
  if (!detail_is_open() && detail_asked_menu() && sidebar_allowed() &&
      !menu_is_open()) {
    menu_open();
    leftByUp = 0;
  }
  // PÓS-REPRODUÇÃO. O proximo episodio reabre a busca de fonte com o id novo;
  // o titulo relacionado sai do player e abre o detalhe, que e onde o dono
  // escolhe se quer mesmo assistir.
  { int t = 0, e = 0;
    if (waitingSource != 2 && posplay_asked_episode(&t, &e) && player_is_open()) {
      // O MESMO CAMINHO do botao de proximo episodio do player, logo acima, e
      // nao um atalho proprio.
      //
      // Este bloco tinha um caminho curto (compor o id na mao e chamar
      // addons_fetch) que NUNCA rodou: posplay_event zerava o pedido ao
      // fechar o painel, e so a correcao em posplay.c abriu este portao. Ao
      // abrir, tres coisas que o atalho nao fazia passaram a importar:
      //
      //   - player_end SALVA o progresso do episodio que acabou. Sem ele,
      //     maratonar nunca marcava nada como visto.
      //   - player_set_episode atualiza epT/epE, o rotulo da barra e os
      //     marcos de introducao. Sem ele o player seguia se dizendo no
      //     episodio anterior, e o proximo player_end gravaria o
      //     progresso do episodio NOVO por cima do ANTIGO.
      //   - fetchToPlayer pede LEGENDA tambem, e compoe o id por targetPlayer
      //     (que ja corta no ':' — era o que o atalho reimplementava a mao).
      int title_text = player_index();
      player_end();
      player_open(title_text, NULL);
      player_set_episode(t, e);
      // DEPOIS de player_set_episode, e a ordem e o conserto de um bug
      // que so existe nesta ordem invertida: definir_episodio retoma a posicao
      // quando o episodio pedido E o que o item aponta. Apontar antes faria o
      // episodio NOVO herdar o progresso do que acabou — quem apertasse OK aos
      // 85% comecaria o seguinte aos 85%.
      //
      // Apontar, porem, tem de acontecer: e de ci->temporada/ci->episodio que
      // o proximo pos-reproducao descobre qual episodio oferecer.
      cat_point_episode(title_text, t, e);
      milestone("posplay: proximo episodio");
      fetchToPlayer();
      waitingSource = 1;
    } }
  { int i = posplay_asked_title();
    if (i >= 0) {
      const CatItem *ci = cat_item(i);
      HomeItem it;
      player_end();
      memset(&it, 0, sizeof it);
      it.idx_ = i;
      it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.art_img   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.title_text = ci ? ci->title_text : NULL;
      it.genre_name = ci ? ci->genre_name : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_open(&it);
    } }

  // WATCH QUEUE (queue.c): a movie that played to its END hands over to the next
  // queued title. Its page opens; in binge mode it also starts playing (below).
  { static int endWatched;
    int end_pos = player_is_open() && player_with_video() && video_finished();
    if (end_pos && !endWatched) {
      const CatItem *ci = cat_item(player_index());
      if (ci && !strcmp(ci->kind, "movie")) {
        const QueueItem *px;
        queue_remove(ci->imdb);
        px = queue_next(NULL);
        if (px) {
          int k;
          snprintf(queueOpen, sizeof queueOpen, "%s", px->imdb);
          queuePlay = queue_binge();
          milestone("fila: proximo titulo");
          player_end();
          k = cat_index_by_imdb(px->imdb);
          if (k >= 0) openByIndex(k); else desc_request_title(px->imdb);
        }
      }
    }
    endWatched = end_pos; }
  // Up next panel in the player (a movie with titles queued): the person picked
  // one, so it opens and plays right away, binge mode or not.
  { char px[32];
    if (player_is_open() && player_asked_queue(px, sizeof px)) {
      int k;
      snprintf(queueOpen, sizeof queueOpen, "%s", px);
      queuePlay = 1;
      milestone("fila: escolhido no player");
      player_end();
      k = cat_index_by_imdb(px);
      if (k >= 0) openByIndex(k); else desc_request_title(px);
    } }
  if (queuePlay && detail_is_open()) {
    const CatItem *d = cat_item(detail_index());
    if (d && !strncmp(d->imdb, queueOpen, strlen(queueOpen))) {
      queuePlay = 0;
      detail_request_play();
    }
  }

  see_all_update(dt, now);
  // O guia publica o fio de carga e bombeia o EPG mesmo fechado — barato, e e
  // o que deixa o zap por CH+/- responder na segunda tecla em vez de na
  // vigesima. Com o player num canal, epg_step alimenta o banner "agora".
  guide_update(dt, now);
  if (player_is_open()) epg_step();
  ctx_update(dt, now);
  // "Start from beginning" in the Resume row's poster menu: the same path as
  // OK on that card (open the page, play the card's episode), with the
  // resume lock of the "Watch from the beginning" button.
  { int i = ctx_asked_of_start();
    HomeItem it;
    if (i >= 0 && cat_item(i) && !detail_is_open() && !player_is_open()) {
      if (!(screen == SCREEN_HOME && home_item_focused(&it) && it.idx_ == i)) {
        const CatItem *ci = cat_item(i);
        memset(&it, 0, sizeof it);
        it.idx_ = i;
        it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                             248.0f, 372.0f };
        it.art_img   = ci->poster[0] ? ci->poster : ci->backdrop;
        it.title_text = ci->title_text; it.genre_name = ci->genre_name; it.meta = ci->meta;
      }
      cwPlayT = cwPlayE = 0;
      episodeDaResumed(i, &cwPlayT, &cwPlayE);
      openTitle(&it);
      detail_request_of_start();
    } }
  { int i = ctx_asked_details();
    if (i >= 0) {
      const CatItem *ci = cat_item(i);
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.idx_ = i;
      it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.art_img   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.title_text = ci ? ci->title_text : NULL;
      it.genre_name = ci ? ci->genre_name : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_open(&it);
    } }
  // Titulo escolhido na grade: abre o detalhe, como se tivesse vindo da home.
  { int idx = see_all_asked_open();
    if (idx >= 0) {
      const CatItem *ci = cat_item(idx);
      // A grade nao tem retangulo de origem para a transicao crescer a partir
      // dele: o card fica na tela que esta saindo. Entra centrado, do tamanho
      // de um cartaz — o detalhe cobre a tela em seguida de qualquer forma.
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.idx_ = idx;
      it.rect = (GfxRect){ NV_SCREEN_W * 0.5f - 124.0f, NV_SCREEN_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.art_img   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.title_text = ci ? ci->title_text : NULL;
      it.genre_name = ci ? ci->genre_name : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_open(&it);
    } }
  switch (screen) {
    case SCREEN_EXPLORE:   explore_update(dt, now);   break;
    case SCREEN_SEARCH:      search_update(dt, now);      break;
    case SCREEN_DISCOVER: showcase_update(dt, now); break;
    case SCREEN_LIBRARY: library_update(dt, now); break;
    case SCREEN_SCHEDULE:     schedule_ui_update(dt, now);   break;
    case SCREEN_PROFILE:     break;
    case SCREEN_SETTINGS:    settings_update(dt, now);    break;
    case SCREEN_DIAGNOSTICS: diagnostics_update(dt, now); break;
    default:              home_update(dt, now);       break;
  }
  // TRAILER NO DESTAQUE: so com a home na frente de tudo. A lista e a mesma
  // ordem de app_event — o que come tecla antes da home tambem esta na
  // frente dela na tela.
  // NO profile_picker_done() HERE: the profile picker always comes with
  // tela = SCREEN_CHOICE_PROFILE, so SCREEN_HOME already says it is gone. That flag
  // only turns on when someone picks in the picker, and with one profile (or a
  // saved choice) app_start goes straight to the Home without it: the hero
  // trailer then never started for the whole session.
  home_trailer_step(screen == SCREEN_HOME && homeReady && login_done() &&
                     !player_is_open() && !player_mini_active() && !detail_is_open() && !spanel_is_open() &&
                     !menu_is_open() && !ctx_is_open() && !see_all_is_open() && !notices_is_open() &&
                     !notices_card_is_open() && !sintro_is_open() && !pip_intro_is_open() &&
                     !whatsnew_is_open() && !whatsnew11_is_open() && !whatsnew12_is_open() &&
                     !whatsnew13_is_open() && !whatsnew131_is_open() && !whatsnew132_is_open() &&
                     !whatsnew133_is_open() && !whatsnew134_is_open() && !whatsnew139_is_open() && !whatsnew1312_is_open() && !whatsnew142_is_open() && !whatsnew148_is_open() && !telemetry_is_open() &&
                     !rec_intro_is_open() && !update_is_open() && !schedule_notice_is_open() &&
                     !recommend_is_open() && !rec_send_is_open() && !tracks_is_open() &&
                     !episodes_is_open() && !stream_sheet_is_open() && !guide_overlay_is_open() &&
                     !log_is_open(),
                     dt, now);
  trailer_update(now);
  profile_update(dt, now);
  spanel_update(dt, now);
  recommend_update(dt, now);
  rec_send_update(dt, now);
  sintro_update(dt, now);
  whatsnew_update(dt, now);
  whatsnew11_update(dt, now);
  whatsnew12_update(dt, now);
  whatsnew13_update(dt, now);
  whatsnew131_update(dt, now);
  whatsnew132_update(dt, now);
  whatsnew133_update(dt, now);
  whatsnew134_update(dt, now);
  whatsnew139_update(dt, now);
  whatsnew1312_update(dt, now);
  whatsnew142_update(dt, now);
  whatsnew148_update(dt, now);
  telemetry_update(dt, now);
  rec_intro_update(dt, now);
  update_update(dt, now);
  schedule_notice_update(dt, now);
  notices_update(dt, now);
  // Lembretes de programa: so com alguem dentro do app (nao no login nem na
  // escolha de perfil), uma conferencia por segundo no maximo.
  if (session_logged_in() && screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE) {
    char lid[80], lname[120], lbase[600];
    CatItem it;
    glem_step(dt, now);
    // "Assistir" no cartao: o canal em tela cheia, de onde a pessoa estiver.
    if (waitingSource != 2 && glem_asked_watch(lid, sizeof lid, lname, sizeof lname,
                                                     lbase, sizeof lbase) &&
        guide_item_of_channel(lid, lname, lbase, &it)) {
      if (player_mini_active()) player_close_mini();
      playChannel(&it);
    }
  }
  pip_intro_update(dt, now);
  if(screen==SCREEN_SOCIAL) social_update(dt, now);
  if(screen==SCREEN_ADDONS) addons_ui_update(dt, now);
}

// O corpo do desenho de TELA. Saiu de app_draw para uma funcao propria por
// um motivo unico: os `return` daqui (login, escolha de perfil, estado vazio da
// home) impediam qualquer coisa de ser desenhada DEPOIS deles, e o painel de
// log tem de aparecer tambem nessas telas — que sao exatamente onde o app ja
// travou uma vez.
// CAMADAS DO PONTEIRO (pointer.h): cada folha ou modal que tem o teclado
// descarta, antes de se desenhar, os alvos de quem ficou por baixo — o
// ponteiro so pode focar o que as setas focariam. A pergunta e a mesma que o
// roteador de app_event faz ("esta aberta?"), so que na ordem do desenho.
#define LAYER_IF(is_open_f) do { if (is_open_f) pointer_layer(); } while (0)

// TUDO QUE FICA ATRAS DO PAINEL DE SALVOS: a tela, "Ver tudo", o cartaz com
// menu, o detalhe e o menu lateral. Funcao propria para spanel_bg poder
// pinta-la direto ou uma vez so, dentro do FBO do fundo parado.
static void drawScreen(Screen_ t, Uint32 now) {
    switch (t) {
      case SCREEN_EXPLORE:   explore_draw(now);   break;
      case SCREEN_GUIDE:       guide_draw(now);       break;
      case SCREEN_SEARCH:      search_draw(now);      break;
      case SCREEN_DISCOVER: showcase_draw(now); break;
      case SCREEN_LIBRARY: library_draw(now); break;
      case SCREEN_SCHEDULE:     schedule_ui_draw(now);   break;
      case SCREEN_PROFILE:     profile_draw(now);     break;
      case SCREEN_SOCIAL:     social_draw(now);     break;
      case SCREEN_ADDONS:     addons_ui_draw(now);   break;
      case SCREEN_SETTINGS:    settings_draw(now);    break;
      case SCREEN_DIAGNOSTICS: diagnostics_draw(now); break;
      default:              home_draw(now);       break;
    }
}

// Draws the crossfade of swapScreen on top of the screen just drawn. Called
// before the detail, menus and the top bar, which stay solid during the fade.
static void drawSwap(Uint32 now) {
  if (!swapPhase) return;
  if (detail_is_open() || see_all_is_open() || player_is_open() ||
      spanel_visible() || anim_policy_reduced || !gfx_snap_ok()) {
    swapPhase = 0;
    return;
  }
  if (swapPhase == 1) {
    // The old screen's state is still intact: screens reset themselves when
    // they OPEN (swapScreen), not when they close.
    gfx_snap_begin();
    gfx_no_crop();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawScreen(swapOf, now);
    gfx_no_crop();
    gfx_snap_finish();
    swapPhase = 2;
    swapEm = now;
    swapT = 0.0f;
  } else {
    // Progress from the FRAME delta, capped at two 60 Hz frames: the first
    // frame of a new screen is the expensive one (blurred background, text,
    // the extra render above), and on the wall clock that single long frame
    // ate most of the fade, which then looked like the old hard cut.
    Uint32 d = now - swapEm;
    swapEm = now;
    if (d > 33u) d = 33u;
    swapT += (float)d / NV_SWAP_MS;
  }
  float t = swapT;
  if (t >= 1.0f) { swapPhase = 0; return; }
  // Ease-out: the old screen gets out of the way fast, the tail is gentle.
  float u = 1.0f - t;
  gfx_snap_draw_alpha(u * u * u);
}

static void drawBehindOfPanel(void *ctx) {
  Uint32 now = *(const Uint32 *)ctx;
  // "Ver tudo" cobre a tela de tras por completo (fundo opaco), entao a home
  // nao precisa ser desenhada por baixo — a mesma conta do detail_covers_screen.
  if (!detail_covers_screen() && !see_all_is_open()) {
    drawScreen(screen, now);
    drawSwap(now);
  }
  LAYER_IF(see_all_is_open());
  if (!detail_covers_screen()) see_all_draw(now);
  // Com o painel de Salvos na tela o menu do cartaz e desenhado DEPOIS dele
  // (drawScreens): e o painel que o abre, e por baixo ele ficaria sob o veu.
  if (!spanel_visible() || detail_is_open()) {
    LAYER_IF(ctx_is_open());
    // O observador do OK e global; a dica do menu de cartaz so faz sentido
    // quando a Home tem um titulo focado. Em Ajustes, Agenda e nas outras
    // telas o OK pertence a comandos diferentes.
    if (ctx_is_open() || (screen == SCREEN_HOME && homeReady &&
        home_can_options_title() && !menu_is_open() && !detail_is_open() &&
        !see_all_is_open() && !player_is_open() && !spanel_is_open()))
      ctx_draw(now);
  }
  LAYER_IF(detail_is_open());
  detail_draw(now);
  // A barra superior aparece nas telas principais e some no detalhe e no
  // player, que usam a tela inteira. Ela nao desloca o conteudo da esquerda.
  if (menu_visible() && sidebar_allowed() && !detail_is_open()) {
    LAYER_IF(menu_is_open());
    menu_draw(now);
  }
  if (screen == SCREEN_HOME && !detail_is_open()) home_draw_about(now);
}

static void drawScreens(Uint32 now) {
  static int bgModalSettingsReady;
  static Uint32 modalIsOpenEm;
  int modalSettings = screen == SCREEN_SETTINGS && settings_modal_is_open();
  int modalAddons = screen == SCREEN_ADDONS && addons_ui_modal_is_open();
  if (!modalSettings && !modalAddons) bgModalSettingsReady = 0;
  if (screen == SCREEN_LOGIN)          { login_draw(now);     return; }
  if (screen == SCREEN_CHOICE_PROFILE) { profile_picker_draw(now); return; }
  if (enteringProfile) {
    static const int dx[8] = {0, 26, 36, 26, 0, -26, -36, -26};
    static const int dy[8] = {-36, -26, 0, 26, 36, 26, 0, -26};
    GfxRect bg = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
    int active = (int)((now / 95u) % 8u);
    gfx_color(bg, 0.0f, 0.018f, 0.018f, 0.023f, 1.0f);
    for (int i = 0; i < 8; i++) {
      float alpha = 0.18f + 0.82f * (float)((i - active + 8) % 8) / 7.0f;
      GfxRect point = {NV_SCREEN_W * 0.5f + dx[i] - 8,
                       NV_SCREEN_H * 0.5f + dy[i] - 8, 16, 16};
      gfx_color(point, 0.5f, 1.0f, 1.0f, 1.0f, alpha);
    }
    return;
  }

  // A HOME PODE FICAR PRONTA DEPOIS DO ARRANQUE, e ate agora ninguem reparava.
  //
  // homeReady saia de home_start() e nunca mais era reavaliada. Num pacote
  // COM arte prebaked ela nasce 1 e o defeito nao existe — que e o caso de todo
  // pacote que este projeto ja montou. Num pacote SEM arte (o distribuivel, e o
  // do alvo Tizen, onde o .wgt e read-only) ela nasce 0, o catalogo chega pelo
  // sync segundos depois, home_update monta as fileiras — e o app segue
  // desenhando "Preparando seu catalogo..." para sempre, com 32 fileiras
  // prontas atras. MEDIDO no navegador: "[home] 32 fileiras vindas do catalogo"
  // no log, estado vazio na tela.
  if (!homeReady && home_has_rows()) {
    homeReady = 1;
    printf("[app] catalog arrived after boot: home released\n");
    fflush(stdout);
  }

  // Estado vazio de verdade, em vez de uma tela preta que parece travamento.
  if (!homeReady && screen == SCREEN_HOME && !player_is_open() && !detail_is_open()) {
    GfxRect bg = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    TxtLine t, sb;
    gfx_color(bg, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    t = txt_line(TXT_TITLE2, "Getting your catalog ready…", 255, 255, 255, 255);
    txt_draw(t, (NV_SCREEN_W - t.w) * 0.5f, 460.0f);
    sb = txt_line(TXT_BODY,
                   sync_state() == SYNC_RUNNING
                     ? "Fetching your add-ons and what you were watching."
                     : "If this does not move on, check your add-ons in your account.",
                   160, 162, 170, 255);
    txt_draw(sb, (NV_SCREEN_W - sb.w) * 0.5f, 546.0f);
    if (menu_visible() && sidebar_allowed()) menu_draw(now);
    return;
  }

  if ((modalSettings || modalAddons) && !player_is_open() && !detail_is_open() && !spanel_visible()) {
    swapPhase = 0;   // the modal reuses the snapshot FBO
    GfxRect screenWhole = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    int canBlur = gfx_snap_ok() && gfx_blur_available(2);
    float entry;
    if (!bgModalSettingsReady) modalIsOpenEm = now;
    if (!bgModalSettingsReady || !canBlur) {
      if (canBlur) {
        gfx_snap_begin();
        gfx_no_crop();
        glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      // A barra superior entra na captura junto com Ajustes. O modal so e
      // desenhado depois do desfoque, portanto fica acima das duas camadas.
      drawBehindOfPanel(&now);
      if (canBlur) {
        gfx_no_crop();
        gfx_snap_finish();
        gfx_blur_generate(2, gfx_snap_texture(), 0.0f);
        bgModalSettingsReady = 1;
      }
    }
    // O fundo ganha 25% do desfoque e um leve escurecimento adicional.
    // Ambos acompanham a mesma rampa para o efeito nao saltar ao abrir.
    entry = !canBlur || anim_policy_reduced ? 1.0f :
      anim_smooth((float)(now - modalIsOpenEm) / 280.0f);
    if (canBlur) {
      gfx_snap_draw();
      gfx_blur_draw(2, screenWhole, 0.25f * entry);
    }
    gfx_color(screenWhole, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f * entry);
    LAYER_IF(1);
    if (modalSettings) settings_modal_draw(now);
    else addons_ui_modal_draw(now);
    return;
  }

  // O player cobre tudo; desenhar o que esta atras dele e trabalho jogado fora
  // — a mesma conta que ja valia para o cartao de detalhe esticado.
  // ...exceto enquanto o video do preview do guia CRESCE para a tela cheia: ai
  // o guia continua em volta do furo que anda (player_draw).
  if (!player_is_open() || player_window_animating(NULL, NULL, NULL, NULL)) {
    // O FUNDO PARADO DO PAINEL DE SALVOS: com o painel inteiro na tela, tudo
    // que fica atras dele e pintado UMA vez num FBO, ja com o veu, e os quadros
    // seguintes desenham so a copia e o painel. Ver spanel_bg em
    // saved_panel.c para a medida da C9 que motivou isto.
    //
    // SO NA HOME e so sem outra camada no meio: menu, cartaz com menu, "Ver
    // tudo" e detalhe mudam por baixo do painel ou pedem o proprio desenho. A
    // copia e refeita quando o catalogo troca (fileiras novas por baixo) e cai
    // assim que o painel comeca a fechar.
    { int canStop = screen == SCREEN_HOME && !detail_is_open() && !see_all_is_open() &&
                      (!ctx_is_open() || ctx_of_panel()) && !menu_is_open() &&
                      !player_mini_active();
      spanel_bg(canStop, cat_revision(), drawBehindOfPanel, &now); }
    // Depois do menu: as duas camadas de "Salvos" escurecem a tela inteira e
    // tem de ficar por cima de tudo que a home desenhou, inclusive da rail.
    LAYER_IF(spanel_is_open());
    if (spanel_visible() && !detail_is_open()) {
      spanel_draw(now);
      LAYER_IF(ctx_is_open());
      if (ctx_is_open() || spanel_can_options_title()) ctx_draw(now);
    }
  }
  LAYER_IF(player_is_open());
  player_draw(now);
  // O overlay do guia vai POR CIMA do player — o video continua atras do fundo
  // a 94%, que e o que diz "a TV nao parou" enquanto se troca de canal.
  if (guide_overlay_is_open()) { pointer_layer(); guide_draw(now); }
  LAYER_IF(episodes_is_open());
  episodes_draw();
  LAYER_IF(stream_sheet_is_open());
  // Uma folha recem fechada ainda tem alguns quadros de fade. Durante a
  // abertura da fonte, ela nao deve aparecer por cima da arte de carregamento.
  // Se a pessoa abriu Fontes de proposito, o painel continua utilizavel.
  if (!player_loading() || stream_sheet_is_open()) stream_sheet_draw(now);
  LAYER_IF(tracks_is_open());
  if (!player_loading() || tracks_is_open()) tracks_draw(now);
  LAYER_IF(tracks_time_is_open());
  tracks_time_draw(now);
}

static void app_draw_(Uint32 now);
void app_draw(Uint32 now) {
  app_draw_(now);
  trailer_draw_sound(now);   // speaker cue after a sound toggle
  if (screen == SCREEN_HOME) home_draw_message(now);
  crash_draw(now);
}
static void app_draw_(Uint32 now) {
  // COM O PAINEL DE LOG ABERTO A INTERFACE NAO E PINTADA.
  //
  // O painel e um cartao de tela quase cheia e opaco (alpha 0.94): pintar a
  // home por baixo dele seria uma SEGUNDA camada de tela cheia, e gfx.c ja
  // mediu que duas dessas derrubam a Mali-G71 da TV para ~40fps. Nada se perde
  // visualmente — nao ha nada visivel por baixo — e o que aparece na moldura de
  // 56px e a cor de limpeza do quadro, que o main.c ja pintou.
  //
  // As animacoes nao param por isso: elas avancam em app_update, que
  // continua rodando. O video tambem continua tocando; o que ele perde e o furo
  // de alpha que o revela, entao o plano de video fica coberto enquanto o
  // painel esta em pe — que e o comportamento desejado para quem parou o app
  // para LER o log.
  // THE SCREENSAVER COVERS EVERYTHING: nothing under it is visible, so
  // nothing under it is drawn (same reasoning as the log panel above). With
  // the Home still painted underneath, the TV's GPU spent several full-screen
  // layers per frame and the slow zoom stuttered (Roro, 2026-12-07).
  if (!log_is_open() && screensaver_covers()) { screensaver_draw(now); return; }
  if (!log_is_open()) drawScreens(now);
  if (enteringProfile && !log_is_open()) return;
  // O explicador fica ACIMA de qualquer tela (menos do painel de log, que e
  // ferramenta de diagnostico): ele e a primeira coisa que a pessoa ve depois
  // desta atualizacao, e nada pode aparecer por cima dele.
  player_mini_draw(now);
  LAYER_IF(sintro_is_open());
  if (!log_is_open()) sintro_draw(now);
  LAYER_IF(whatsnew_is_open());
  if (!log_is_open()) whatsnew_draw(now);
  LAYER_IF(whatsnew11_is_open());
  if (!log_is_open()) whatsnew11_draw(now);
  LAYER_IF(whatsnew12_is_open());
  if (!log_is_open()) whatsnew12_draw(now);
  LAYER_IF(whatsnew13_is_open());
  if (!log_is_open()) whatsnew13_draw(now);
  LAYER_IF(whatsnew131_is_open());
  if (!log_is_open()) whatsnew131_draw(now);
  LAYER_IF(whatsnew132_is_open());
  if (!log_is_open()) whatsnew132_draw(now);
  LAYER_IF(whatsnew133_is_open());
  if (!log_is_open()) whatsnew133_draw(now);
  LAYER_IF(whatsnew134_is_open());
  if (!log_is_open()) whatsnew134_draw(now);
  LAYER_IF(whatsnew139_is_open());
  if (!log_is_open()) whatsnew139_draw(now);
  LAYER_IF(whatsnew1312_is_open());
  if (!log_is_open()) whatsnew1312_draw(now);
  LAYER_IF(whatsnew142_is_open());
  if (!log_is_open()) whatsnew142_draw(now);
  LAYER_IF(whatsnew148_is_open());
  if (!log_is_open()) whatsnew148_draw(now);
  LAYER_IF(telemetry_is_open());
  if (!log_is_open()) telemetry_draw(now);
  LAYER_IF(rec_intro_is_open());
  if (!log_is_open()) rec_intro_draw(now);
  LAYER_IF(update_is_open());
  if (!log_is_open()) update_draw(now);
  LAYER_IF(schedule_notice_is_open());
  if (!log_is_open()) schedule_notice_draw(now);
  // A central so aparece com a pessoa DENTRO do app: no login e na escolha de
  // perfil nao ha para quem avisar, e o relogio do toast so comeca a contar
  // no primeiro quadro em que ele pode ser visto (ver notices.c).
  // (profile_picker_done NAO serve de guarda: "Voltar: continuar como X" sai
  // da escolha com `sair`, nunca com `concluido`, e a central ficaria muda.)
  if (!log_is_open() && !player_is_open() && session_logged_in() &&
      screen != SCREEN_LOGIN && screen != SCREEN_CHOICE_PROFILE)
    notices_draw(now);
  // O cartao do lembrete fica acima do player e da tela: e um aviso com hora.
  LAYER_IF(glem_card_is_open());
  if (!log_is_open() && session_logged_in() && screen != SCREEN_LOGIN &&
      screen != SCREEN_CHOICE_PROFILE)
    glem_draw(now);
  LAYER_IF(rec_send_is_open());
  if (!log_is_open()) rec_send_draw(now);
  LAYER_IF(recommend_is_open());
  if (!log_is_open()) recommend_draw(now);
  LAYER_IF(pip_intro_is_open());
  if (!log_is_open()) pip_intro_draw(now);
  LAYER_IF(diagnostics_intro_is_open());
  if (!log_is_open()) diagnostics_intro_draw(now);
  // The screensaver covers everything but the log panel.
  if (!log_is_open()) screensaver_draw(now);
  LAYER_IF(log_is_open());
  log_draw();
}

int app_wants_quit(void) { return quit; }

void app_end(void) {
  notices_end();   // saida limpa: apaga a marca de sessao viva
  if (threadSourceLive) {
    // O encerramento acontece depois do laco de desenho: aqui podemos
    // aguardar o transporte para fechar player/AVPlay e os demais modulos em
    // ordem segura. Se ainda estiver RUNNING, invalida a resposta antes do
    // join; o worker so escreve seu proprio slot. A espera pode durar
    // ST_DEADLINE_S quando a rede nao responde, e e uma limitacao de teardown,
    // nao um join bloqueante no fio de desenho durante a UI.
    if (atomic_load_explicit(&sourceJob.state, memory_order_acquire) == FJOB_RUNNING) {
      newGenSource();
      clearSourcePending();
    }
    pthread_join(threadSource, NULL);
    threadSourceLive = 0;
    atomic_store_explicit(&sourceJob.state, FJOB_IDLE, memory_order_release);
  }
  waitingSource = 0;
  player_end();
  video_end();    // solta o nome LS2 antes do processo sumir (deploy mata sem aviso)
  settings_end();
  diagnostics_end();
  library_end();
  explore_end();
  profile_end();
  search_end();
  home_end();
}
