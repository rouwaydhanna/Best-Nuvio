// Screen router.
//
// Before this, main.c decided between home and detail with an if. With menu, search,
// library, ajustes and player, that if would become a tangle where each screen
// has to know about the others — and the rule of "who eats the key" would be scattered
// across six files. Here there is a CURRENT screen and a single order of
// priority, written in one place.
//
// Order of who receives the D-pad, from top to bottom:
//   1. player  — covers the whole screen
//   2. detail  — layer over the current screen
//   3. menu    — layer over the current screen
//   4. the current screen (home, search, library or ajustes)
#include "ponteiro.h"
#include "app.h"
#include "registro.h"
#include "addonsui.h"
#include "login.h"
#include "sessao.h"
#include "perfis.h"
#include "perfilsel.h"
#include "sync.h"
#include "traktauth.h"
#include "simklauth.h"
#include "simkl.h"
#include "listas.h"
#include "text.h"
#include "tex_cache.h"
#include "artehero.h"
#include "arteescolha.h"
#include "vertudo.h"
#include "guia.h"
#include "guialembrete.h"   /* notice of the guide's programme reminder */
#include "epg.h"
#include "posplay.h"
#include "ctxmenu.h"
#include "marco.h"
#include <string.h>
#include "home.h"
#include "trailer.h"
#include "detail.h"
#include "menu.h"
#include "busca.h"
#include "discover.h"
#include "biblioteca.h"
#include "explorar.h"
#include "agendaui.h"
#include "agenda.h"
#include "agendaviso.h"
#include "perfil.h"
#include "salvos.h"
#include "recomenda.h"
#include "recenviar.h"
#include "salvospainel.h"
#include "salvosintro.h"
#include "novidades.h"
#include "novidades11.h"
#include "novidades12.h"
#include "novidades13.h"
#include "novidades131.h"
#include "novidades132.h"
#include "novidades133.h"
#include "novidades134.h"
#include "novidades139.h"
#include "novidades1312.h"
#include "novidades142.h"
#include "novidades148.h"
#include "telemetria.h"
#include "avisos.h"
#include "recintro.h"
#include "atualizacao.h"
#include "pipintro.h"
#include "social.h"
#include "ajustes.h"
#include "anim.h"
#include "diagnostico.h"
#include "debrid.h"
#include "player.h"
#include "streams.h"
#include "plugins.h"
#include "stalker.h"
#include "xtream.h"
#include "fontepref.h"
#include "video.h"
#include "addons.h"
#include "idioma.h"
#include "descoberta.h"
#include "seriealias.h"
#include "proximo.h"
#include "trakt.h"
#include "visto.h"
#include "faixas.h"
#include "episodios.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

// A debrid link expires in minutes; one minute is enough slack for the user to
// press Play right after opening the title without paying for an extra search.
#define NV_LINK_VALIDO_MS 60000
// A URL can answer the probe well and still hang when the player
// opens the real content. A movie does not go through the channel watchdog, so without this
// deadline the screen stays on "loading" forever and the person has to open the
// sheet to choose another source by hand.
#define VOD_FONTE_PRAZO_MS 30000
#define VOD_FONTE_BUFFER_MS 30000
// HOW MANY SOURCES THE AUTOMATIC MODE HANDS THE PLAYER IN ONE PLAYBACK: the first
// plus those of "Outra fonte se falhar" in Ajustes. Up to 1.4.3 it was 8 fixed, and
// each one is one more file on the debrid account (issue #130).
#define VOD_FONTE_MAX_TENTATIVAS (1 + ajustes_fonte_repor())

// TEST DOOR: "abrir:tt0121955" in /tmp/nuvio-key (main.c) opens the title
// by the same path as a recommendation or notice — without navigating to it
// by arrows. Getting to South Park through search with the on-screen keyboard is dozens of
// keys; here it is one line.
static char abrirTeste[64];
void app_abrir_titulo(const char *imdb) {
  snprintf(abrirTeste, sizeof abrirTeste, "%s", imdb ? imdb : "");
}

static int aguardandoFonte;
static Tela perfilVoltarTela;
static int perfilTrocaPelaBarra;
// Episode that the "Continuar assistindo" card ANNOUNCED when OK asked
// to play (issue #93). Armed in the home_pediu_tocar branch and consumed by the
// detail_pediu_reproduzir branch, in place of episodioAlvo — which at this
// moment does not yet have the episode list nor the "next" that
// continuar_desenhar computed to draw the card.
static int cwTocarT, cwTocarE;
static pthread_t fioFonte;
static int fioFonteVivo;                  // 0 = channel chose without the thread
static _Atomic int fonteEscolhida = -2;   // release/acquire entre verificacao e UI
// Stalker's create_link blocks the network. The request carries a copy of the id;
// no network thread reads player_id_canal(), which may change during a zap.
static _Atomic unsigned stalkerGeracao;
enum { FJOB_IDLE, FJOB_RUNNING, FJOB_DONE };
enum { FJOB_NONE, FJOB_ADDON, FJOB_CANAL, FJOB_STALKER };
typedef struct {
  _Atomic int estado;
  int tipo;
  int renovando;
  int resultado;
  Uint32 prazo;
  unsigned geracao;
  char id[80];
  char url[4096];
} FonteJob;
static FonteJob fonteJob;
static unsigned fontePedidoGeracao;
static int fontePendenteTipo;
static int fontePendenteRenovando;
static unsigned fontePendenteGeracao;
static char fontePendenteId[80];
static int stalkerRenovando;

// CHANNEL WATCHDOG. The per-source check (stream_primeira_boa) costs up to
// ~20 s with dead candidates — measured in the log: 4 of them blew the timeout and
// the channel opened after 19 s of "loading". For live TV the addon's list
// already comes curated (FrostView sends FHD/HD/SD in order), so the channel goes
// STRAIGHT to the first source and this pair watches: it did not open in ~12 s or the
// player flagged an error, try the next in the list without asking the owner anything.
// The sheet was opened with a player WAITING for a source (ajustes_fonte_manual).
// It serves one question only: if it closes with no choice, who tells the player?
// Without this, leaving the sheet with Back would leave the screen on "loading"
// forever — the source request had already been consumed and nobody else would come.
static int    folhaParaTocar;
// How many consecutive link renewals a portal channel gets before becoming an
// error. Three: a link that expired renews on the first; a portal that is down
// fails all three and stops trying in ~36 s instead of never.
#define CANAL_STALKER_TENTATIVAS 3
static int    stalkerTentativas;
static int    canalFonteIdx = -1;         // index in the streams list, -1 = outside
static Uint32 canalFonteDesde;            // when the current source was requested
// Only the automatic mode uses the fallback. A manual choice is an explicit
// decision of the owner and must not be swapped for another source behind the screen's back.
static int    fonteVODAutomatica;
static int    fonteVODTentativas;
static Uint32 fonteVODDesde;
static void limparFonteVOD(void);
#define CANAL_FONTE_PRAZO_MS 12000
// SHORT DEADLINE for a source that HAS ALREADY PROVEN to be bad. The playlist check
// (stream_canal_primeira_viva) classifies each candidate before playing; when
// the chosen one is merely "mute" — it did not return the playlist within 3 s — giving it the
// same 12 s as a healthy source would stack wait upon wait. MEASURED on the LG on a
// channel that was down: 3 s of checking + 12 s of watchdog PER SOURCE.
// The 12 s still apply to the LIVE source, which is where they exist to
// serve: a heavy 4K channel legitimately takes that long to open.
#define CANAL_FONTE_PRAZO_MUDA_MS 4000
// FREEZE AFTER OPENING. A live channel with 12 s of frozen picture has already
// lost — unlike a movie, there is nothing to recover by waiting: what
// passed, passed. The number is the same as the opening deadline on purpose, and for
// the same scale reason: a network spike that fills the buffer again
// ends MUCH sooner than that, so what survives 12 s is not a spike, it is a dead
// source. Going lower risks switching source on a hiccup that would have passed.
#define CANAL_TRAVA_MS 12000
#define CANAL_ABRE_TETO_MS 45000   // with a full buffer and no frame; see the watchdog

static PerfilDados perfilPendente;
static int perfilSucesso;
static _Atomic int perfilCarga; // 0=ocioso, 1=rede, 2=snapshot pronto
static _Atomic unsigned perfilGeracao = 1;
static pthread_mutex_t perfilTrava = PTHREAD_MUTEX_INITIALIZER;
typedef struct { unsigned geracao; int perfil; char conta[96]; } PerfilPedido;
static void *carregarPerfil(void *u) {
  PerfilPedido *pedido=u;
  PerfilDados novo={0};
  int sucesso=trakt_perfil(&novo);
  pthread_mutex_lock(&perfilTrava);
  // An account/profile switch invalidates the response. The worker finishes, but never
  // publishes an old identity nor leaves a stale snapshot in the queue.
  if(pedido->geracao==atomic_load_explicit(&perfilGeracao,memory_order_acquire) &&
     atomic_load_explicit(&perfilCarga,memory_order_relaxed)==1 && sessao_logada() &&
     perfis_ativo()==pedido->perfil && !strcmp(sessao_usuario(),pedido->conta)){
    perfilSucesso=sucesso;
    perfilPendente=novo;
    atomic_store_explicit(&perfilCarga,2,memory_order_release);
  }
  pthread_mutex_unlock(&perfilTrava);
  free(pedido);
  return NULL;
}
static void invalidarPerfil(void) {
  atomic_fetch_add_explicit(&perfilGeracao,1,memory_order_acq_rel);
  atomic_store_explicit(&perfilCarga,0,memory_order_release);
  pthread_mutex_lock(&perfilTrava);memset(&perfilPendente,0,sizeof perfilPendente);perfilSucesso=0;pthread_mutex_unlock(&perfilTrava);
  perfil_definir_dados(NULL);
}
static void pedirPerfil(void) {
  pthread_t t;
  int esperado = 0;
  PerfilPedido *pedido;
  perfil_definir_carregando(1);
  if (!atomic_compare_exchange_strong(&perfilCarga, &esperado, 1)) return;
  pedido=calloc(1,sizeof *pedido);
  if(!pedido){atomic_store(&perfilCarga,0);perfil_definir_erro("Nao foi possivel iniciar a consulta. Tente novamente.");return;}
  pedido->geracao=atomic_load_explicit(&perfilGeracao,memory_order_acquire);
  pedido->perfil=perfis_ativo();
  snprintf(pedido->conta,sizeof pedido->conta,"%s",sessao_usuario());
  if (pthread_create(&t, NULL, carregarPerfil, pedido) == 0) pthread_detach(t);
  else { free(pedido); atomic_store(&perfilCarga,0); perfil_definir_erro("Nao foi possivel iniciar a consulta. Tente novamente."); }
}

// The check makes one request per candidate source and blocks; on a
// thread of its own the screen keeps going at 60fps showing "Abrindo fonte" (Opening source).
static void *escolherFonte(void *u) {
  FonteJob *job = u;
  // Up to 8: in a typical list of 12, the first ones are usually from the same
  // provider and fail together when the file is not cached. Testing few
  // returned "no source works" with good sources just ahead. It is 8 AT
  // MOST and one at a time, stopping at the first that works; with "Primeira da
  // lista" streams.c reduces it to 1 (issue #130).
  job->resultado = stream_primeira_boa(8);
  atomic_store_explicit(&job->estado, FJOB_DONE, memory_order_release);
  return NULL;
}
// THE SAME FOR A CHANNEL, off the drawing thread. stream_canal_primeira_viva
// creates the probe threads and JOINS them — and it was called straight from the
// drawing loop: each channel opened in the guide cost up to CANAL_PRAZO_S (3 s) of
// frozen screen, measured on the owner's C9 (21/09/2026: `upd=3012` on every channel, "the
// guide keeps freezing"). The watchdog deadline is also decided here, with the
// class of the chosen one, and read by the loop when fonteEscolhida stops being -2.
static Uint32 canalFontePrazo;
static void *escolherFonteCanal(void *u) {
  FonteJob *job = u;
  int e;
  e = stream_canal_primeira_viva(8);
  job->prazo = (e >= 0 && !stream_canal_prazo_longo(e))
                  ? CANAL_FONTE_PRAZO_MUDA_MS : CANAL_FONTE_PRAZO_MS;
  // -1 only happens when ALL answered saying they have no segment.
  // Then there is nothing to try, but the first in the list with the watchdog is still
  // better than an error screen with no attempt at all.
  if (e < 0) e = stream_automatico();
  job->resultado = e;
  atomic_store_explicit(&job->estado, FJOB_DONE, memory_order_release);
  return NULL;
}
static void *escolherFonteStalker(void *u) {
  FonteJob *job = u;
  char url[4096];
  int ok = stalker_resolver(job->id, url, sizeof url);
  // The worker publishes only to its own job. The consumer checks the generation and the
  // id after the acquire; no old response touches the current session's
  // mailbox.
  snprintf(job->url, sizeof job->url, "%s", ok ? url : "");
  job->resultado = ok ? 0 : -1;
  atomic_store_explicit(&job->estado, FJOB_DONE, memory_order_release);
  return NULL;
}
static unsigned novaGeracaoFonte(void) {
  return atomic_fetch_add_explicit(&stalkerGeracao, 1, memory_order_acq_rel) + 1;
}
static void limparFontePendente(void) {
  fontePendenteTipo = FJOB_NONE;
  fontePendenteRenovando = 0;
  fontePendenteGeracao = 0;
  fontePendenteId[0] = 0;
}
static void limparFonteVOD(void) {
  fonteVODAutomatica = 0;
  fonteVODTentativas = 0;
  fonteVODDesde = 0;
}
static int iniciarFonteJob(int tipo, unsigned geracao, const char *id, int renovando) {
  FonteJob *job = &fonteJob;
  if (fioFonteVivo || atomic_load_explicit(&job->estado, memory_order_acquire) != FJOB_IDLE)
    return 1; // single-flight: the caller schedules and the polling starts later
  job->tipo = FJOB_NONE;
  job->renovando = 0;
  job->resultado = -1;
  job->prazo = 0;
  job->geracao = 0;
  job->id[0] = 0;
  job->url[0] = 0;
  job->tipo = tipo;
  job->renovando = renovando;
  job->geracao = geracao;
  if (id) snprintf(job->id, sizeof job->id, "%s", id);
  atomic_store_explicit(&job->estado, FJOB_RUNNING, memory_order_release);
  if (pthread_create(&fioFonte, NULL,
                     tipo == FJOB_STALKER ? escolherFonteStalker :
                     tipo == FJOB_CANAL ? escolherFonteCanal : escolherFonte,
                     job) != 0) {
    atomic_store_explicit(&job->estado, FJOB_IDLE, memory_order_release);
    return -1;
  }
  fioFonteVivo = 1;
  return 0;
}
static int pedirFonteJob(int tipo, unsigned geracao, const char *id, int renovando) {
  int r = iniciarFonteJob(tipo, geracao, id, renovando);
  if (r == 1) {
    fontePendenteTipo = tipo;
    fontePendenteRenovando = renovando;
    fontePendenteGeracao = geracao;
    snprintf(fontePendenteId, sizeof fontePendenteId, "%s", id ? id : "");
    return 1;
  }
  if (r < 0) return -1;
  return 0;
}
#include "catalogo.h"
#include "gfx.h"
#include "catalogo.h"
#include "layout.h"
#include <stdio.h>

static Tela tela = TELA_HOME;
static int sair = 0;
static int saiuPorCima;       // UP at the upper limit hands focus to the menu
// The bar is a navigation layer, but it cannot compete with the TV Guide nor
// with a minimised channel. Keeping the rule here prevents each screen from inventing its
// own notion of PiP/Guide.
static int sidebar_permitida(void) {
  return tela != TELA_GUIA && !player_mini_ativo();
}
// perfis_ativo() at the moment the selection screen opened. It serves only one
// question: did the person SWITCH profile, or confirm the same one? Now that the screen
// appears on every startup, confirming the same profile is the common case — and a reload
// (invalidating Trakt, reapplying settings, a whole sync cycle of ~8
// requests) on a profile that did not change would be paying the switching price on every
// opening of the app.
static int perfilAntes = 1;
// The selection finishes first; the Home only becomes visible after this profile's
// resume has gone through the metadata addon (or the network deadline).
static int entrandoPerfil;
static Uint32 entrandoPerfilEm;

// The detail needs the REAL rectangle of where the card came from so the flight can start
// from there. Each screen that opens a title hands over its own; when none does
// (the case of the menu or of an index coming from outside), it falls back to the whole screen.
static void abrirTitulo(const HomeItem *it) {
  const CatItem *c;
  if (!it || !it->arte) return;
  c = cat_item(it->indice);
  if (c) {
    CatItem edit = *c;
    if (seriealias_aplicar(&edit)) {
      cat_atualizar_item(it->indice, &edit);
      c = cat_item(it->indice);
    }
  }
  // ITEM WITH ID "tmdb:<n>" — a search result from a TMDB addon (the owner,
  // 20/09/2026: "there are titles from search that when opened come with no art and
  // no information"). The detail asks Cinemeta for everything by imdb, and
  // /meta/series/tmdb:456.json answers 404: no seasons, no episodes,
  // addons with no source. Resolution through TMDB/Cinemeta continues in the
  // background, but the detail opens already with the result's art. If that lookup
  // fails, OK still needs to show the chosen title.
  if (c && !c->imdbFonte[0] &&
      (!strncmp(c->imdb, "tmdb:", 5) ||
       (strncmp(c->imdb, "tt", 2) && c->tmdb > 0)) && desc_chave_tmdb() &&
      desc_chave_tmdb()[0] && !desc_titulo_buscando()) {
    desc_pedir_titulo_tmdb(c->tmdb > 0 ? c->tmdb : atol(c->imdb + 5),
                           !strcmp(c->tipo, "series") ? "tv" : "movie");
  }
  detail_abrir(it);
}

static void abrirPorIndice(int i) {
  const CatItem *c = cat_item(i);
  if (!c || (!c->backdrop[0] && !c->poster[0])) return;
  HomeItem it;
  GfxRect tudo = { 0, 0, NV_TELA_W, NV_TELA_H };
  // The `it` is on the STACK and this function filled in all the fields EXCEPT the index —
  // which went as garbage. As the library and search open through here, any
  // title chosen in them led to the same movie. The home did not suffer because it
  // hands over the whole HomeItem, already with the index.
  //
  // The field exists precisely because of this defect, and its comment in
  // home.h already warned: "faltava, e por isso o detalhe abria sempre o item 0" (it was missing, and that is why the detail always opened item 0).
  // Zeroing the struct beforehand guarantees that the next new field is born defined instead
  // of repeating the story.
  memset(&it, 0, sizeof it);
  it.indice = i;
  it.rect = tudo;
  it.arte = c->backdrop[0] ? c->backdrop : c->poster;
  it.titulo = c->titulo;
  it.genero = c->genero;
  it.meta = c->meta;
  abrirTitulo(&it);
}

// Builds the id the addons expect. For a series it is "tt1234567:season:episode";
// without the two numbers the response comes back EMPTY with HTTP 200, and that is why
// addons_buscar hard-coded ":1:1" — which made the whole series show the sources of
// episode 1, whichever was chosen.
static void idDoAlvo(const CatItem *ci, char *dst, size_t n) {
  int t = 0, e = 0;
  const char *id;
  if (!ci) { if (n) dst[0] = 0; return; }
  id = cat_id_fonte(ci);
  if (!strcmp(ci->tipo, "series")) {
    if (!detail_ep_foco(&t, &e) || t < 1 || e < 1) {
      t = ci->temporadaFonte > 0 ? ci->temporadaFonte :
          ci->temporada > 0 ? ci->temporada : 1;
      e = ci->episodio > 0 ? ci->episodio : 1;
    }
    snprintf(dst, n, "%s:%d:%d", id, t, e);
  }
  else
    snprintf(dst, n, "%s", id);
}

// The Diagnostico screen was opened by the 1.4.2 card, not by Ajustes.
static int diagDaHome;

static void trocarTela(Tela nova) {
  if (nova == tela) return;
  tela = nova;
  // Each screen resets its own state when opened: going back to search with
  // the text from two navigations ago would be junk, not useful memory.
  switch (tela) {
    case TELA_EXPLORAR:   explorar_iniciar();   break;
    case TELA_GUIA:       guia_abrir();         break;
    case TELA_BUSCA:      busca_iniciar();      break;
    case TELA_DESCOBRIR: discover_iniciar_tela(); break;
    case TELA_BIBLIOTECA: biblioteca_iniciar(); break;
    case TELA_AGENDA:     agendaui_iniciar();   break;
    case TELA_PERFIL:     perfil_abrir(); pedirPerfil(); break;
    case TELA_AJUSTES:    ajustes_iniciar();    break;
    case TELA_DIAGNOSTICO: diagnostico_iniciar(); break;
    default: break;
  }
}

static void alvoPlayer(char *alvo, size_t tam) {
  const CatItem *c = cat_item(player_indice());
  const char *id;
  int t, e;
  player_episodio_atual(&t, &e);
  // Channel on air: the id frozen at open time wins over the index, which a
  // catalog republish may already have pointed at a different item.
  if (player_id_canal()[0]) { snprintf(alvo,tam,"%s",player_id_canal()); return; }
  if (!c) { alvo[0] = 0; return; }
  id = cat_id_fonte(c);
  if (t > 0 && e > 0) snprintf(alvo,tam,"%s:%d:%d",id,t,e);
  else snprintf(alvo,tam,"%s",id);
}
static void buscarParaPlayer(void) {
  char alvo[64]; alvoPlayer(alvo,sizeof alvo);
  const char *idC = player_id_canal();
  // A new episode opens a new cycle of sources. The automatic source of the
  // previous episode must not contaminate the watchdog or the exclusion list.
  limparFonteVOD();
  // STAMP THE TARGET BEFORE ASKING (issue #101). The list that comes back now
  // knows which episode it belongs to; without this nobody can tell "the list
  // for E6" from "the list for E5 that nobody invalidated". See streams.h.
  stream_definir_alvo(alvo);
  if (idC[0]) { addons_buscar(alvo,"tv"); addons_buscar_legendas(alvo,"tv"); return; }
  {
    const CatItem *c = cat_item(player_indice());
    if (c && alvo[0]) {
      addons_buscar(alvo,c->tipo);
      addons_buscar_legendas(alvo,c->tipo);
    }
  }
}
// BASE ID OF THE TITLE BEING PLAYED, without ":season:episode".
//
// It is the key of the source preference, and it is the TITLE's on purpose:
// issue #56 asks that the next episode stay on the previous one's source, so
// one record per episode would be useless — it would only exist after the
// person had already chosen on that episode.
//
// A live channel has no preference: its list is different on every zap, the
// "provider" is the same for all of the addon's channels, and what rules there
// is the dead-source watchdog. It returns empty, and empty turns all this off.
static void idBaseDoTitulo(char *dst, size_t tam) {
  const CatItem *c;
  if (tam) dst[0] = 0;
  if (player_id_canal()[0]) return;
  c = cat_item(player_aberto() ? player_indice() : detail_indice());
  if (!c || !c->imdb[0]) return;
  fontepref_id_base(cat_id_fonte(c), dst, (unsigned)tam);
}

static void abrirFontesDoTitulo(void) {
  int idx=player_aberto()?player_indice():detail_indice();
  const CatItem *item=cat_item(idx);
  int t=0,e=0;
  char linha[240]="";
  stream_folha_identidade(item);
  if(player_aberto()) {
    stream_folha_contexto(player_linha_episodio());
  } else if(item && !strcmp(item->tipo,"series") && detail_ep_foco(&t,&e) && t>0 && e>0) {
    snprintf(linha,sizeof linha,"T%d E%d",t,e);
    for(int i=0;i<cat_n_episodios(idx);i++) {
      const CatEp *ep=cat_episodio(idx,i);
      if(ep && ep->temporada==t && ep->episodio==e && ep->nome[0]) {
        snprintf(linha,sizeof linha,"T%d E%d · %s",t,e,ep->nome);
        break;
      }
    }
    stream_folha_contexto(linha);
  } else stream_folha_contexto("");
  stream_folha_abrir();
}

static void episodioDoDetalhe(void) {
  int t=0,e=0;
  detail_ep_foco(&t,&e);
  player_definir_episodio(t,e);
}

// Stalker portal channel: the source does NOT come from an addon, and the
// link is single-use.
//
// Each playback asks for a new `create_link`. Storing the URL would be the one
// mistake this path does not forgive: it lasts minutes, and what survives
// pause, zap and reopening the app is the `cmd`, which lives in stalker.c.
//
// Blocks ~200-600 ms on the TV, on the drawing thread. It is the same cost the
// addon branch next to it already pays: stream_canal_primeira_viva creates
// threads and JOINS them here, spending up to half a second per dead source.
// One request is less than that, and the channel will not open without it.
static int montarCanalStalker(const char *id, const char *url) {
  Stream s;
  if (!id || !id[0] || !url || !url[0]) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.rotulo, sizeof s.rotulo, "%s", "Portal IPTV");
  snprintf(s.provedor, sizeof s.provedor, "%s", "stalker");
  s.fileIdx = -1;
  stream_definir_lista(&s, 1);
  return 0;
}

// Xtream channel: the URL is stable and comes from the registration (see
// xtream.h). It does not hit the network; it is the same list format as ONE
// source of the Stalker portal.
static int resolverCanalXtream(void) {
  Stream s;
  char url[4096];
  if (!xtream_url(player_id_canal(), url, sizeof url)) return -1;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.rotulo, sizeof s.rotulo, "%s", "Xtream");
  snprintf(s.provedor, sizeof s.provedor, "%s", "xtream");
  s.fileIdx = -1;
  stream_definir_lista(&s, 1);
  return 0;
}

// Only a single worker may exist. The drawing thread only joins after DONE;
// while RUNNING, a switch invalidates by generation and schedules the next
// request. This way Xtream (synchronous) does not wait for Stalker and addon
// does not reuse the handle.
static void processarFonteJob(void) {
  FonteJob *job = &fonteJob;
  int tipo, renovando, resultado, estado, mesmoId = 1;
  Uint32 prazo;
  unsigned geracao;
  char id[80], url[4096];
  int aplicar;
  if (!fioFonteVivo ||
      atomic_load_explicit(&job->estado, memory_order_acquire) != FJOB_DONE)
    return;
  pthread_join(fioFonte, NULL);
  fioFonteVivo = 0;
  estado = atomic_load_explicit(&job->estado, memory_order_relaxed);
  (void)estado;
  tipo = job->tipo; renovando = job->renovando; resultado = job->resultado;
  prazo = job->prazo; geracao = job->geracao;
  snprintf(id, sizeof id, "%s", job->id);
  snprintf(url, sizeof url, "%s", job->url);
  atomic_store_explicit(&job->estado, FJOB_IDLE, memory_order_release);
  aplicar = geracao == fontePedidoGeracao &&
            geracao == atomic_load_explicit(&stalkerGeracao, memory_order_acquire);
  if (tipo == FJOB_STALKER) {
    const char *idAtual = player_id_canal();
    mesmoId = idAtual[0] && !strcmp(id, idAtual);
    if (renovando) {
      int sessao = (player_aberto() || player_mini_ativo()) && !player_quer_sair();
      if (aplicar && mesmoId && sessao && resultado == 0 && url[0] &&
          montarCanalStalker(id, url) == 0) {
        const Stream *s = stream_item(0);
        stalkerRenovando = 0;
        stalkerTentativas++;
        stream_definir_atual(0);
        canalFonteIdx = 0;
        canalFonteDesde = SDL_GetTicks();
        if (s) player_definir_fonte(s->url);
        marco("canal: link renovado");
      } else if (aplicar && mesmoId) {
        stalkerRenovando = 0;
        canalFonteIdx = -1;
        if (sessao) {
          if (player_mini_ativo()) player_fechar_mini();
          else player_erro_fonte();
        }
      }
      aplicar = 0; // renewal was already applied here, never in the generic block
    } else if (aplicar && mesmoId &&
               (player_aberto() || player_mini_ativo()) && !player_quer_sair() &&
               resultado == 0 && url[0] &&
               montarCanalStalker(id, url) == 0) {
      fonteEscolhida = 0;
      canalFontePrazo = CANAL_FONTE_PRAZO_MS;
    } else if (aplicar) {
      fonteEscolhida = -1;
    }
  } else if (aplicar) {
    fonteEscolhida = resultado;
    if (tipo == FJOB_CANAL) canalFontePrazo = prazo;
  }
  // The old job has been collected. Only now can the slot receive the request
  // that stayed pending during the switch; a new generation makes the pending
  // one obsolete.
  if (fontePendenteTipo &&
      (fontePendenteRenovando || aguardandoFonte == 2) &&
      fontePendenteGeracao == fontePedidoGeracao &&
      fontePendenteGeracao == atomic_load_explicit(&stalkerGeracao, memory_order_acquire)) {
    int pTipo = fontePendenteTipo, pRenovando = fontePendenteRenovando;
    unsigned pGeracao = fontePendenteGeracao;
    char pId[80];
    snprintf(pId, sizeof pId, "%s", fontePendenteId);
    limparFontePendente();
    if (iniciarFonteJob(pTipo, pGeracao, pId, pRenovando) < 0) {
      if (pRenovando) stalkerRenovando = 0;
      else fonteEscolhida = -1;
    }
  }
}
static void cancelarFonteSeSaiu(void) {
  int jobStalker = (fioFonteVivo && fonteJob.tipo == FJOB_STALKER) ||
                   fontePendenteTipo == FJOB_STALKER;
  if (jobStalker &&
      (player_quer_sair() || (!player_aberto() && !player_mini_ativo()))) {
    novaGeracaoFonte();
    stalkerRenovando = 0;
    fonteEscolhida = -1;
    canalFonteIdx = -1;
    limparFontePendente();
  }
}

// NO SOURCE, WITH THE CAUSE ON THE CARD (issue #112). Before this, the generic
// card always came out: "Nao foi possivel abrir a fonte / Abra Fontes para
// escolher outra opcao" (Could not open the source / Open Sources to choose
// another option) — on a channel whose list came back empty, nothing was
// opened and the Sources sheet would be empty, so both sentences sent the
// person to a dead end. In record 1647 (Samsung) there were eight channels
// like that and the report was "black screen". The cause already existed for
// the sources sheet (addons_motivo_vazio); here it becomes the card's title.
// With no known cause (list from cache, or there were sources and none worked)
// the channel still gets a channel-specific phrase, and the movie keeps the
// generic one.
static void erroSemFonte(void) {
  char motivo[160];
  int canal = player_id_canal()[0] != 0;
  int semPlano = debrid_sem_plano();
  // DEBRID ACCOUNT WITHOUT A PLAN comes before everything: it is the cause the
  // person can fix, and "no source works" alone sent them looking for another
  // source from the same service (records 1731-1774). The notice is marked as
  // data.
  if (semPlano && !canal) {
    (void)debrid_sem_plano_novo();
    player_erro_fonte_motivo(i18n(debrid_sem_plano_frase(semPlano)),
        i18n("Abra Fontes para escolher uma fonte direta."));
  } else if (!canal && debrid_fora_de_cache() > 0) {
    // NONE WORKED AND THERE WAS A NON-CACHED TORRENT (TorBox's "P2P"). The
    // automatic mode does not order a download — it only plays what is ready —,
    // but the sheet does. Without this sentence the person read "no source" on
    // a full list.
    player_erro_fonte_motivo(i18n("As fontes torrent desta lista não estão no cache do debrid"),
        i18n("Abra Fontes e escolha uma: o serviço começa a baixar."));
  } else if (addons_motivo_vazio(motivo, sizeof motivo))
    player_erro_fonte_motivo(motivo, canal
        ? i18n("Escolha outro canal no guia ou tente de novo mais tarde.")
        : i18n("Abra Fontes para escolher outra opção ou recarregar."));
  else if (canal)
    player_erro_fonte_motivo(i18n("Nenhuma fonte deste canal abriu agora"),
        i18n("Escolha outro canal no guia ou tente de novo mais tarde."));
  else player_erro_fonte();
}

// TORRENT WITHOUT A URL, HAND-PICKED — TorBox's "P2P".
//
// The sheet handed the choice to player_definir_fonte(s->url), and for a
// torrent that only has an infoHash the url is EMPTY: player_definir_fonte
// returns silently and the player stays on "loading" forever. Records 1739
// (1.4.1) and 2325 (1.4.3): "fonte escolhida: Torrentio 1080p" (source chosen)
// and no "[video] URL" afterwards. Only the automatic mode went through the
// debrid — and the automatic mode, on purpose, only plays what is cached. A
// non-cached torrent on TorBox, therefore, did not play by any path.
//
// Here the choice goes to debrid_resolver_escolhido ON A THREAD OF ITS OWN (the
// debrid network takes seconds, and the TV cannot stop drawing), which tells
// the service to download what it does not have. When finished: play. While
// still downloading: the card says who is downloading and how much is left,
// instead of a frozen screen.
//
// ONE THREAD AT A TIME, like the source one. A new choice with one running
// becomes PENDING and goes out when the previous one finishes; `torrentSessao`
// goes up with each choice, and the response that arrives from an old choice
// is discarded.
typedef struct {
  _Atomic int estado;           // 0 livre, 1 rodando, 2 pronto
  int indice, resultado, pct;
  unsigned geracaoLista, sessao;
  char url[4096], servico[32];
} TorrentJob;
static TorrentJob torrentJob;
static pthread_t fioTorrent;
static int fioTorrentVivo;
static unsigned torrentSessao;
static int torrentPendente = -1;
static unsigned torrentPendenteGeracao;

static void *resolverTorrentEscolhido(void *u) {
  TorrentJob *j = u;
  j->resultado = stream_resolver_escolhida(j->indice, j->geracaoLista, j->url,
                                           sizeof j->url, j->servico,
                                           sizeof j->servico, &j->pct);
  atomic_store_explicit(&j->estado, 2, memory_order_release);
  return NULL;
}
static int iniciarTorrentJob(int indice, unsigned geracaoLista) {
  TorrentJob *j = &torrentJob;
  if (fioTorrentVivo) {
    torrentPendente = indice;
    torrentPendenteGeracao = geracaoLista;
    return 1;
  }
  j->indice = indice; j->geracaoLista = geracaoLista; j->sessao = torrentSessao;
  j->resultado = 0; j->pct = -1; j->url[0] = 0; j->servico[0] = 0;
  atomic_store_explicit(&j->estado, 1, memory_order_release);
  if (pthread_create(&fioTorrent, NULL, resolverTorrentEscolhido, j) != 0) {
    atomic_store_explicit(&j->estado, 0, memory_order_release);
    return -1;
  }
  fioTorrentVivo = 1;
  return 0;
}
// Manual choice of a torrent: opens the player on "loading" (the caller has
// already opened it) and asks the debrid for the url.
static void pedirTorrentEscolhido(int indice) {
  torrentSessao++;
  torrentPendente = -1;
  if (iniciarTorrentJob(indice, stream_lista_geracao()) < 0) {
    player_erro_fonte();
    return;
  }
  player_toast(i18n("Pedindo o torrent ao serviço de debrid…"), 5000);
}
static void processarTorrentJob(void) {
  TorrentJob *j = &torrentJob;
  int valido;
  if (!fioTorrentVivo ||
      atomic_load_explicit(&j->estado, memory_order_acquire) != 2)
    return;
  pthread_join(fioTorrent, NULL);
  fioTorrentVivo = 0;
  atomic_store_explicit(&j->estado, 0, memory_order_release);
  // The response is only valid for the SAME choice, in the same list, with the
  // player still waiting for it: a new episode, another chosen source or the
  // player closed midway make the old response play nothing.
  valido = j->sessao == torrentSessao && player_aberto() && !player_quer_sair() &&
           stream_atual() == j->indice && stream_lista_geracao() == j->geracaoLista;
  if (valido) {
    if (j->resultado == 1 && j->url[0]) {
      player_definir_fonte(j->url);
    } else if (j->resultado == DEBRID_BAIXANDO) {
      char titulo[160];
      const char *serv = j->servico[0] ? j->servico : "debrid";
      if (j->pct >= 0)
        snprintf(titulo, sizeof titulo, i18n("O %s está baixando este torrent (%d%%)"),
                 serv, j->pct);
      else
        snprintf(titulo, sizeof titulo, i18n("O %s está baixando este torrent"), serv);
      player_erro_fonte_motivo(titulo,
          i18n("Ele fica na sua conta: escolha esta fonte de novo em alguns minutos."));
    } else if (j->resultado == 0 && debrid_sem_plano()) {
      player_erro_fonte_motivo(i18n(debrid_sem_plano_frase(debrid_sem_plano())),
          i18n("Abra Fontes para escolher uma fonte direta."));
    } else if (j->resultado == 0) {
      player_erro_fonte_motivo(i18n("O serviço de debrid não abriu este torrent"),
          i18n("Abra Fontes para escolher outra opção."));
    } else {
      player_erro_fonte();
    }
  }
  if (torrentPendente >= 0) {
    int i = torrentPendente;
    torrentPendente = -1;
    if (iniciarTorrentJob(i, torrentPendenteGeracao) < 0 && player_aberto())
      player_erro_fonte();
  }
}

// Movies/series have no channel watchdog because there is no switching of
// stations. Even so, the URL probe does not prove the decoder will accept the
// file: some links answer HTTP 200 and the uMS stays in load with no error. If
// the automatic mode fell into that case, it removes the candidate from the
// queue and verifies the next; manual choice is left intact.
// Requests verification of the next automatic candidate, with the player
// session open. 0 when it could not even be requested (already showed the
// error).
static int pedirProximaFonteVOD(void) {
  unsigned geracao = novaGeracaoFonte();
  aguardandoFonte = 2;
  fontePedidoGeracao = geracao;
  fonteEscolhida = -2;
  limparFontePendente();
  if (pedirFonteJob(FJOB_ADDON, geracao, NULL, 0) < 0) {
    aguardandoFonte = 0;
    limparFonteVOD();
    player_erro_fonte();
    return 0;
  }
  return 1;
}
static void tentarProximaFonteVOD(void) {
  Uint32 desde;
  int atual, motivo = 0;
  if (!fonteVODAutomatica || player_id_canal()[0] || !player_aberto() ||
      player_quer_sair() || aguardandoFonte != 0 || !fonteVODDesde) return;
  desde = SDL_GetTicks() - fonteVODDesde;
  if (video_falhou() || player_fonte_falhou()) motivo = 1;
  else if (player_carregando() && desde > VOD_FONTE_PRAZO_MS) motivo = 2;
  else if (video_bufferando_ms() > VOD_FONTE_BUFFER_MS) motivo = 3;
  if (!motivo) return;

  atual = stream_atual();
  if (atual >= 0) stream_automatico_excluir(atual);
  if (fonteVODTentativas >= VOD_FONTE_MAX_TENTATIVAS ||
      stream_automatico() < 0) {
    printf("[fonte] automatico VOD sem proxima candidata (motivo=%d, %d de %d)\n",
           motivo, fonteVODTentativas, VOD_FONTE_MAX_TENTATIVAS);
    fonteVODAutomatica = 0;
    player_erro_fonte();
    return;
  }
  if (!pedirProximaFonteVOD()) return;
  printf("[fonte] automatico VOD descartou %d; verificando proxima (%d/%d)\n",
         atual, fonteVODTentativas + 1, VOD_FONTE_MAX_TENTATIVAS);
  marco("fonte VOD travou; tentando proxima");
}

// PLAY A CHANNEL, directly — the guide's "OK watches" and the CH+/- zap.
//
// The guide hands over a ready CatItem (full addon id, type "channel"): a
// channel that has already passed through the catalog gets its index, the
// others enter via cat_acrescentar — the player reads everything from
// cat_item. It reuses the same teardown as the next episode: the old flow
// stops before the new one asks for a source, and aguardandoFonte=1 sends the
// choice to stream_primeira_boa, like the detail's Play — with no sources
// sheet in between, which for a live channel would only get in the way of
// zapping.
static void tocarCanal(const CatItem *it) {
  int ni;
  if (!it || !it->imdb[0]) return;
  ni = cat_indice_por_imdb(it->imdb);
  if (ni < 0) ni = cat_acrescentar(it);
  if (ni < 0) return;
  limparFonteVOD();
  if (player_aberto()) player_encerrar();
  player_abrir(ni, NULL);
  // cat_acrescentar and cat_definir_tudo run together: if a republish got in
  // between the two, ni is no longer the channel. The mark guarantees the
  // session.
  player_marcar_canal(it);
  novaGeracaoFonte();        // invalida qualquer resolver do canal anterior
  limparFontePendente();
  canalFonteIdx = -1;             // new channel: watchdog re-arms at the end of the search
  stalkerTentativas = 0;          // new channel: the renewal ceiling starts over
  stalkerRenovando = 0;            // resposta de renovacao antiga sera descartada
  // A portal channel is not in any addon: asking would mean waiting for the
  // deadline of all of them to receive an empty list, with the person staring
  // at "loading".
  if (!stalker_e_id(it->imdb) && !xtream_e_id(it->imdb)) {
    // Only the addon that published the channel answers for it; see alvoBase in
    // addons.c and what FrostView being down used to cost.
    addons_definir_origem(guia_canal_origem());
    addons_buscar(it->imdb, "tv");
    addons_definir_origem(NULL);
  }
  aguardandoFonte = 1;
  marco("guia: buscando fontes do canal");
}

// THE CHANNEL ON AIR GOES TO THE GUIDE, without reloading (25/09/2026). The
// same flow only changes rectangle: from full screen (or the corner PiP) to
// the 800x450 preview, with the window moving in steps
// (player_minimizar_para_guia). The guide focuses the channel's row and stops
// following the focus with the preview — only OK on another channel changes
// what plays. It is the path for: Back on a channel opened from the guide,
// Blue on the mini guide strip, and Guide on the bar with the PiP on air.
static void guiaComCanalNoAr(void) {
  char id[80];
  float x, y, w, h;
  snprintf(id, sizeof id, "%s", player_id_canal());
  guia_preview_rect(&x, &y, &w, &h);
  if (player_mini_ativo()) player_mini_no_guia(x, y, w, h);
  else player_minimizar_para_guia(x, y, w, h);
  if (tela != TELA_GUIA || !guia_aberta()) {
    if (tela == TELA_GUIA) guia_abrir();
    else trocarTela(TELA_GUIA);
  }
  guia_adotar_canal(id);
  printf("[guia] canal no ar foi para o preview, sem recarregar\n");
  fflush(stdout);
}

// Did the home load? Without art in the package it does not load, and until
// now that CRASHED the app: app_iniciar returned 0 and main exited with code
// 1. On an owner's package this never happened because the art came along;
// on a distributable package, which cannot carry anyone's art or credentials,
// this was the behavior of EVERYONE's FIRST run — the app opened and closed,
// before even the login screen.
static int homePronta;

int app_iniciar(const char *dirArte) {
  diagnostico_recuperar_checkpoint();
  homePronta = home_iniciar(dirArte);
  novidades148_dir(dirArte);
  if (!homePronta)
    printf("[app] sem arte no pacote: a home so aparece depois do primeiro sync\n");
  menu_iniciar();
  perfil_iniciar();
  // BEFORE the first sync and the first discovery: salvos_aplicar_catalogo
  // marks `naLista` in the cached catalog, so the panel and the Library
  // already open correct on the first frame. Reading afterwards would make the
  // local list flicker.
  salvos_iniciar();
  // THE PINNED LISTS, FOR THE SAME REASON AND BEFORE THE FIRST HOME. A Trakt
  // list that the Library brought to the Home only becomes a row when
  // lst_iniciar reinjects its folder into colecoes.c; calling this only when
  // OPENING the Library, the row would vanish from the home on every restart
  // until the person went there.
  lst_iniciar();
  agenda_iniciar();
  // THE REMEMBERED SOURCE, in the same way and for the same reason: it is read
  // before the first Play, which may happen seconds after startup when the
  // person opens straight into "Continue watching".
  fontepref_iniciar();
  // THE HAND-PICKED ART (#142) too, before the first highlight: without it
  // read, the hero would open on the automatic photo and change on the next
  // frame.
  arteesc_iniciar();
  // SAME REASON, ANOTHER LIST: the recommendations cache stores title and
  // poster, so the Social tab of the BLUE panel draws on the first frame,
  // before a catalog exists and before the network answers. This does not open
  // a connection — that is done by recomenda_verificar, further down, with the
  // home already up.
  recomenda_iniciar();
  // With no account, the app opens on login. With a saved session it does not
  // even go through it — asking for the code again at every startup would be
  // the same as not having saved it.
  if (sessao_logada()) {
    tela = TELA_HOME;
    // With a saved session the cycle starts at startup: it is what brings the
    // person's addons and Trakt, without which the home shows only what came in
    // the package.
    sync_iniciar();
    // THE PROFILE CHOICE OPENS HERE, and not a few seconds from now.
    //
    // It already appeared on an account with more than one profile, but only
    // when the sync answered: the home appeared first and was COVERED later —
    // the worst of both worlds, because the person saw another profile's list
    // for a moment. With the profile cache read in perfis_carregar_ativo() the
    // question can already be asked on the first frame.
    //
    // This costs the measured startup NOTHING: home_iniciar() up there has
    // already built the home from the cache ("catalogo do cache na tela", 844
    // ms on the TV) before this line, and the update loop keeps feeding the
    // home behind the choice screen. The screen is a LAYER in front of a ready
    // home, not a step before it.
    if (perfis_precisa_escolher()) {
      tela = TELA_ESCOLHA_PERFIL;
      perfilAntes = perfis_ativo();
      perfilsel_iniciar();
    }
  } else {
    tela = TELA_LOGIN;
    login_iniciar();
  }
  return 1;
}

void app_evento(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { sair = 1; return; }

  // The first-open explainer blocks the rest of the interface until it is
  // acknowledged or closed. It appears on the Home, but belongs to the
  // Diagnostics flow and therefore must come before any global shortcut.
  if (diagnostico_intro_aberto()) {
    diagnostico_intro_evento(e);
    return;
  }

  // THE LOG PANEL COMES BEFORE EVERYTHING, including login.
  //
  // It is a diagnostic tool, and the moment it is most needed is precisely when
  // the app is stuck on a screen — the freeze that motivated the Tizen DOM
  // panel happened AT LOGIN. Routed after login, the red key would not arrive
  // there and the panel would be useless where it matters most. While open it
  // swallows the whole keyboard, including the KEYUP of the touch that opened
  // or closed it (see the note on the trap in registro.c).
  if (registro_evento(e)) return;
  // THE NOTICES CENTER comes right after the log panel: with the toast on
  // screen BLUE/CH+ open the list, and with the list open it eats the keyboard.
  // Outside those two states it touches nothing (see avisos.h).
  if (avisos_evento(e)) return;
  // THE PROGRAM REMINDER CARD, on any screen: while it is up, the side arrows,
  // OK and Back are its own (see guialembrete.h).
  if (glem_evento(e)) return;

  // Login comes before everything, including the player: while there is no
  // account the rest of the app has no data at all to operate on. The profile
  // choice comes right after, because it defines WHO the rest of the app will
  // sync for.
  if (tela == TELA_LOGIN)          { login_evento(e);     return; }
  if (tela == TELA_ESCOLHA_PERFIL) { perfilsel_evento(e); return; }
  if (entrandoPerfil) return;

  // TOGGLE THE SAVED PANEL, WITH A COOLDOWN — and the cooldown is the fix.
  //
  // THE BLUE KEY CHANGED OWNER. Up to this version it opened the "Sua
  // atividade" (Your activity) panel (perfil_abrir_lateral), a summary of
  // minutes watched. Now it opens "Salvos" (Saved). The change was requested
  // this way: the remote's fastest shortcut should answer "what did I save to
  // watch?", which leads to an action, and not "how many minutes did I watch?",
  // which is a report. Whoever pressed BLUE out of habit is warned once by the
  // explainer in salvosintro.c.
  //
  // `!e->key.repeat` alone does not hold back a HELD key on a TV remote. SDL's
  // `repeat` flag applies to the repetition that SDL ITSELF generates from a
  // keyboard; the TV firmware sends a held key as a sequence of SEPARATE
  // KEYDOWNs, each with repeat=0. This block then toggled open/close/open/close
  // several times per second, and what the person sees is their name's panel
  // "appearing and disappearing too fast to choose anything" — the report in
  // issue #11.
  //
  // 400 ms: above the repeat interval of any remote and well below two
  // deliberate taps. It applies in both directions (open and close), because
  // the defect does not distinguish: it is the second event that is left over.
  if(e->type==SDL_KEYDOWN && !e->key.repeat &&
     (e->key.keysym.sym==SDLK_s || e->key.keysym.scancode==NV_SCANCODE_BLUE) &&
     tela==TELA_HOME && !player_aberto() && !player_mini_ativo() &&
     !detail_aberto() && !vertudo_aberta() && !menu_aberto()) {
    static Uint32 ultimoToque;
    Uint32 agoraTecla = SDL_GetTicks();
    if (agoraTecla - ultimoToque < 400) return;   // repeticao do firmware
    ultimoToque = agoraTecla;
    if(spainel_aberto())spainel_fechar();
    else spainel_abrir();
    return;
  }

  // THE FIRST-TIME EXPLAINER IS THE HIGHEST of all, after login. It appears only
  // once and asks one question; anything answering underneath it would move the
  // focus of a screen the person is not even seeing.
  if (sintro_aberto()) { sintro_evento(e); return; }
  // The news card is the other "first time": same reason, same height. THE PiP
  // QUESTION comes BEFORE it: it decides the fate of a video that is on air —
  // Back here chooses "close the video", it does not merely close a card.
  if (pipintro_aberto()) { pipintro_evento(e); return; }
  if (novidades_aberto()) { novidades_evento(e); return; }
  // The 1.1 card comes right after, and eats left/right like the Social one:
  // there are seven pages, and letting the key leak would move the home's focus
  // underneath it. Its OK ADVANCES and only closes on the last page — see
  // novidades11.c.
  if (novidades11_aberto()) { novidades11_evento(e); return; }
  if (novidades12_aberto()) { novidades12_evento(e); return; }
  if (novidades13_aberto()) { novidades13_evento(e); return; }
  if (novidades131_aberto()) { novidades131_evento(e); return; }
  if (novidades132_aberto()) { novidades132_evento(e); return; }
  if (novidades133_aberto()) { novidades133_evento(e); return; }
  if (novidades134_aberto()) { novidades134_evento(e); return; }
  if (novidades139_aberto()) { novidades139_evento(e); return; }
  // THE 1.4.2 ONE COMES BEFORE THE 1.4 ONE, and only one of the two appears (see
  // novidades142.c). "Run the diagnostic" opens the screen HERE, in the same
  // event: leaving it for the next frame would give the next card in the queue
  // (telemetry) the chance to open on top of the new screen.
  if (novidades142_aberto()) {
    novidades142_evento(e);
    if (novidades142_pediu_diagnostico()) {
      diagDaHome = 1;
      trocarTela(TELA_DIAGNOSTICO);
      menu_definir_destino(MENU_AJUSTES);
    }
    return;
  }
  // THE 1.4.8 ONE opens Settings (on color) or the speed test HERE, in the same
  // event, for the same reason as the 1.4.2 one right above.
  if (novidades148_aberto()) {
    novidades148_evento(e);
    switch (novidades148_pedido()) {
      case N148_PEDIU_COR:
        ajustes_abrir_na_cor();
        trocarTela(TELA_AJUSTES);
        menu_definir_destino(MENU_AJUSTES);
        break;
      case N148_PEDIU_VELOCIDADE:
        // Same path as the Settings shortcut, but Back returns to the home, where
        // the person came from (diagDaHome), like the 1.4.2 card.
        diagDaHome = 1;
        diagnostico_abrir_velocidade();
        trocarTela(TELA_DIAGNOSTICO);
        menu_definir_destino(MENU_AJUSTES);
        break;
      default: break;
    }
    return;
  }
  if (novidades1312_aberto()) { novidades1312_evento(e); return; }
  if (telemetria_aberto()) { telemetria_evento(e); return; }
  // The Social explainer is of the same family, and eats left/right:
  // letting the key leak to the home would move its focus underneath the card.
  if (recintro_aberto()) { recintro_evento(e); return; }
  if (atualizacao_aberta()) { atualizacao_evento(e); return; }
  if (agendaviso_aberto()) { agendaviso_evento(e); return; }
  if (recomenda_aberta()) { recomenda_evento(e); return; }
  // THE RECOMMEND MODAL sits above the detail, the poster menu and the BLUE
  // key panel — the three doors that open it. Below the notice card, which is
  // a question about another recommendation.
  if (recenviar_aberto()) { recenviar_evento(e); return; }

  // The sources sheet sits above everything: it is a question, and while it is
  // up nothing else should respond to the D-pad.
  if (faixas_aberta()) { faixas_evento(e); return; }
  if (episodios_aberto()) { episodios_evento(e); return; }
  if (stream_folha_aberta()) { stream_folha_evento(e); return; }
  // THE GUIDE OVERLAY sits above the player: when open, it is what receives the
  // D-pad (and the KEYUP of the long OK that marks a favorite — which is why
  // this guard comes before the player and not inside the screen switch).
  if (guia_overlay_aberta()) { guia_evento(e); return; }
  // MINI-PLAYER (PiP): the channel stays in the corner ACROSS THE WHOLE HOME.
  // Back on any screen only steps back one level and the thumbnail stays on
  // air — only on the home, with nothing on top, Back has nowhere left to go
  // and then it belongs to the PiP, closing it for good (the YouTube
  // mini-player gesture on TV). BLUE restores full screen without re-fetching
  // the source; CH+/- zaps without leaving the corner.
  //
  // TELA_GUIA (bucket C / PiP in the guide): Blue and CH+/- already land here
  // BEFORE guia_evento — restore and zap with the full-screen guide open. Back
  // still goes to the guide (leave the guide, PiP stays), as one navigation
  // level.
  if (player_mini_ativo() && !player_mini_no_guia_ativo() && e->type == SDL_KEYDOWN) {
    SDL_Keycode mk = e->key.keysym.sym;
    int msc = e->key.keysym.scancode;
    if ((mk == SDLK_AC_BACK || mk == SDLK_ESCAPE || mk == SDLK_BACKSPACE ||
         mk == SDLK_DELETE || msc == NV_SCANCODE_BACK) &&
        tela == TELA_HOME && !detail_aberto() && !spainel_aberto() &&
        !menu_aberto() && !ctx_aberto() && !vertudo_aberta()) {
      player_fechar_mini(); return;
    }
    if (mk == SDLK_s || msc == NV_SCANCODE_BLUE) { player_restaurar(); return; }
    if (msc == NV_SCANCODE_CH_UP || msc == NV_SCANCODE_CH_DOWN) {
      const char *id = player_id_canal();
      CatItem it;
      if (id[0] && aguardandoFonte != 2 &&
          guia_zap(id, msc == NV_SCANCODE_CH_UP ? 1 : -1, &it)) {
        player_manter_mini();
        tocarCanal(&it);
      }
      return;
    }
  }
  // The PiP may keep following the navigation, but the bar cannot capture the
  // D-pad on top of it. If a channel was minimized while the bar was
  // animating, it closes the layer before handing the keys back.
  if (player_mini_ativo() && menu_aberto()) {
    menu_fechar();
    return;
  }
  // UP on the top edge hands focus to the navigation that sits above the
  // screen.
  if (e->type == SDL_KEYDOWN)
    saiuPorCima = (e->key.keysym.sym == SDLK_UP);
  if (player_aberto()) { player_evento(e); return; }
  if (detail_aberto()) { detail_evento(e); return; }
  // THE POSTER MENU OPENED BY THE PANEL (holding OK on a Saved row) sits on top
  // of it: with both on air, the key belongs to the menu.
  if (spainel_aberto()) {
    if (ctx_aberto()) ctx_evento(e); else spainel_evento(e);
    return;
  }
  if (menu_aberto())   { menu_evento(e);   return; }
  // "See all" sits BETWEEN the home and the detail: it covers the home and the
  // detail covers it. That is why it comes after the detail and before the
  // per-screen routing. The poster menu sits ABOVE everything the home shows:
  // it is modal.
  if (ctx_aberto())     { ctx_evento(e);     return; }
  if (vertudo_aberta()) { vertudo_evento(e); return; }

  switch (tela) {
    case TELA_EXPLORAR:   explorar_evento(e);   break;
    case TELA_GUIA:       guia_evento(e);       break;
    case TELA_BUSCA:      busca_evento(e);      break;
    case TELA_DESCOBRIR: discover_evento(e);  break;
    case TELA_BIBLIOTECA: biblioteca_evento(e); break;
    case TELA_AGENDA:     agendaui_evento(e);   break;
    case TELA_PERFIL:     perfil_evento(e);     break;
    case TELA_SOCIAL:     social_evento(e);     break;
    case TELA_ADDONS:     addonsui_evento(e);   break;
    case TELA_AJUSTES:    ajustes_evento(e);    break;
    case TELA_DIAGNOSTICO: diagnostico_evento(e); break;
    default:              home_evento(e);       break;
  }

  // Up on the highlight or left on the first card opens the top navigation in
  // the same event; deferring one frame would hand the next arrow to the Home.
  if (tela == TELA_HOME && home_pediu_menu() && sidebar_permitida()) {
    menu_abrir();
    saiuPorCima = 0;
  }
}

// The detail screen may ask to open ANOTHER title (a credit from an actor's
// filmography, an item from "More like this"). The switch happens here, and
// not there: reopening itself in the middle of its own drawing is the kind of
// thing that breaks silently, and the router is already the only place that
// knows how to open a title.
// The eye button: mark as WATCHED. It writes full progress to the app's file
// and tells Trakt, which is the source the owner uses on other devices. It
// lives in the router for the same reason as everything else: it is the router
// that knows the catalog and Trakt, and the detail screen does not need to know
// either.
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);
static void marcarAssistidoSeSolicitado(void) {
  const CatItem *c;
  int i;
  if (!detail_pediu_assistido()) return;
  i = detail_indice();
  c = cat_item(i);
  if (!c) return;
  // TOGGLES, and sends to Trakt's HISTORY.
  //
  // It was calling trakt_marcar (which is /scrobble/pause) with duration 1.0 —
  // and that function starts with `durSeg <= 1.0 -> return`. The button only
  // changed the local mirror and Trakt was NEVER informed: it seemed to work
  // and did not. Now it goes through /sync/history, which is the "watched"
  // endpoint.
  //
  // And it toggles instead of only marking: the icon already shows both
  // states, so a button that only adds would have no way to undo a wrong tap.
  // Before: cat_salvar_progresso(i, ..., 1.0). The `durSeg <= 1.0` guard of
  // that function returned before writing — the local mirror never changed,
  // only Trakt did.
  // With no known duration for the item, a whole hour is used as a sentinel:
  // what matters is the percentage (100% or 0%), and that is what sync and row
  // read.
  { int visto = (c->progresso >= 90);
    const double dur = 3600.0;
    cat_salvar_progresso(i, visto ? 0.0 : dur, dur);
    if (c->imdb[0]) {
      trakt_assistido(c->imdb, !visto);
      // SIMKL AND NUVIO ACCOUNT too (visto.c), each if linked. Trakt goes on
      // through the line above, which did not change; without it the only mark
      // was the 100% progress (which the account already understands as
      // finished), and the title's history — what the poster menu reads to say
      // "Desmarcar" (Unmark) — was never written. With Trakt, whoever writes
      // the history is its 2xx.
      visto_titulo(c->imdb, c->tipo, c->temporadas, c->nTemporadas, !visto,
                   visto_destinos());
      if (!trakt_ativo()) cat_historico_definir_id(c->imdb, c->tipo, !visto);
    }
    printf("[app] assistido %s: %s\n", visto ? "desmarcado" : "marcado",
           c->titulo); fflush(stdout); }
}

static void trocaDeTituloSeSolicitada(void) {
  int alvo = detail_pediu_abrir();
  if (alvo >= 0) { abrirPorIndice(alvo); return; }
  // Title that came from OUTSIDE the catalog: discovery fetched the meta on a
  // thread and reports here when it arrived. Opening on the network thread
  // would be touching another thread's screen; this is the only place that
  // opens a title.
  { int novo = desc_titulo_pronto();
    // Request from inside the PLAYER (a related title that is not in the catalog):
    // the detail used to open under the video and nobody saw it — "I click and
    // nothing happens". The path of a title that IS already in the catalog
    // (posplay_pediu_titulo) closes the player first; this one does the same.
    if (novo >= 0) { if (player_aberto()) player_encerrar(); abrirPorIndice(novo); } }
}

void app_atualizar(float dt, Uint32 agora) {
  // Reduced animations apply to EVERY spring and ramp in the app (anim.h), not
  // only to the screens that remembered to ask. One read per frame.
  anim_politica_reduzida = ajustes_animacoes_reduzidas();
  diagnostico_intro_atualizar(dt, agora);
  cancelarFonteSeSaiu();
  processarFonteJob();
  // THE IMAGE QUALITY REACHES THE TWO MODULES THAT CONSUME IT, and only when it
  // changes. tex_cache and artehero do not include ajustes.h on purpose: the
  // texture cache and the url policy have no reason to know a Settings screen
  // exists — the one who knows both things is the router.
  { static int qualAplicada = -1;
    int q = ajustes_qualidade_imagem();
    if (q != qualAplicada) {
      qualAplicada = q;
      tex_qualidade(q);
      artehero_qualidade(q);
    } }
  // The backend must progress even on login, profiles and transitions that
  // return early: pending seek on Tizen and DV fallback deadline on webOS.
  video_bombear();
  if (tela == TELA_LOGIN) {
    login_atualizar(dt, agora);
    // The switch only happens HERE, when the session truly exists — not at the
    // instant the server answered. This way the home never opens with a
    // half-built session.
    if (login_concluido()) {
      // Right after signing in, the first sync cycle: it is what finds out how
      // many profiles the account has, and without it the choice screen would
      // have nothing to show.
      sync_reaplicar_ajustes();
      sync_iniciar();
      tela = TELA_ESCOLHA_PERFIL;
      perfilAntes = perfis_ativo();
      perfilsel_iniciar();
      menu_definir_destino(MENU_INICIO);
    }
    return;
  }

  // Session lost mid-use (renewal refused): going back to login is the only
  // honest way out. Staying on the home would show the package's sample catalog
  // as if it were the person's.
  if (!sessao_logada()) {
    invalidarPerfil();
    tela = TELA_LOGIN;
    login_iniciar();
    return;
  }

  // The Trakt and Simkl links advance EVERY frame, on any screen: both poll.
  // MEASURED on the TV: these two lines used to live inside the `if` of the
  // profile screen (the indentation was misleading), so the poll only ran
  // there — in Settings, where the link is made, "Aguardando a autorizacao"
  // (Waiting for authorization) never moved even though the person had already
  // authorized on the phone.
  traktauth_passo((unsigned)agora);
  simklauth_passo((unsigned)agora);

  if (tela == TELA_ESCOLHA_PERFIL) {
    // The Home keeps loading behind this screen. No long OK or context menu from
    // the previous profile may survive this transition.
    home_cancelar_interacao();
    ctx_fechar();
    sync_passo((unsigned)agora);
    // THE HOME KEEPS BUILDING ITSELF BEHIND THE QUESTION.
    //
    // home_atualizar() starts with sincronizarFileiras(), which is what turns
    // the catalog into rows. Without this line, the catalog that arrives from
    // the cache and the network while the choice screen is up would sit idle,
    // and the home would only start building AFTER the choice — the question
    // would charge the startup the seconds that the 844 ms cache exists to
    // save. It costs one update with no drawing: the choice screen is opaque
    // and the home is not painted here (see desenharTelas).
    home_atualizar(dt, agora);
    perfilsel_atualizar(dt, agora);
    if (perfilsel_pediu_repetir()) { sync_iniciar(); return; }
    if (perfilsel_quer_sair()) {
      if (perfilsel_modo_gerenciar()) {
        perfis_manter_ativo();
        perfilsel_continuar_ativo();
        tela = TELA_AJUSTES;
        menu_definir_destino(MENU_AJUSTES);
        return;
      }
      if (perfilTrocaPelaBarra) {
        perfilTrocaPelaBarra = 0;
        perfis_manter_ativo();
        perfilsel_continuar_ativo();
        tela = perfilVoltarTela;
        menu_definir_destino(tela == TELA_AJUSTES ? MENU_AJUSTES :
                            tela == TELA_BUSCA ? MENU_BUSCAR :
                            tela == TELA_DESCOBRIR ? MENU_DESCUBRIR :
                            tela == TELA_BIBLIOTECA ? MENU_BIBLIOTECA :
                            tela == TELA_AGENDA ? MENU_AGENDA : MENU_INICIO);
        return;
      }
      // Back = "continue with whoever was already there". It only applies when
      // there is a saved choice and it is not behind a PIN — otherwise Back
      // would enter profile 1 by accident, or be the key to the lock.
      if (perfis_pode_dispensar()) {
        perfis_manter_ativo();
        perfilsel_continuar_ativo();
        // The choice screen may have stopped the first cycle while it was still
        // awaiting an answer. Idempotent when it is already running.
        sync_iniciar();
        tela = TELA_HOME;
        entrandoPerfil = 1;
        entrandoPerfilEm = agora;
        cat_trocar_continuar(NULL, 0);
        sync_passo((unsigned)agora);
        desc_refazer_continuar();
        menu_definir_destino(MENU_INICIO);
      }
      return;
    }
    if (perfilsel_concluido()) {
      perfilTrocaPelaBarra = 0;
      // The profile changed the sync's destination: running again brings THIS
      // profile's addons and progress, and not those of the previous profile
      // that the first cycle picked up. Only when it CHANGED: confirming the
      // same profile is the common case now that the screen opens on every
      // startup, and reloading everything there would be charging the price of
      // a switch on every app opening.
      // THE CYCLE MUST CONTINUE EVEN WHEN THE PROFILE DID NOT CHANGE, and that
      // is what I got wrong by economizing here.
      //
      // rodar() STOPS after perfis_puxar() when there is a pending choice — the
      // sync stays interrupted precisely waiting for this screen. If confirming
      // the same profile restarts nothing, the cycle never finishes and the
      // account does NOT SYNC the whole session: the addons, Trakt and progress
      // stay as in the cache from the previous opening. Measured on the owner's
      // TV: he added an addon to the account, confirmed the same profile, and
      // the app kept listing the 4 old addons, with "[sync] ciclo interrompido"
      // (cycle interrupted) as the last line. Confirming the same profile is the
      // COMMON case, so the defect applied to almost every opening for anyone
      // with more than one profile.
      //
      // What remains conditional on the switch is only the EXPENSIVE part:
      // invalidarPerfil() throws away what was already loaded, and reapplying
      // settings only makes sense when the destination changed.
      if (perfis_ativo() != perfilAntes) {
        invalidarPerfil();
        // The plugin list is per profile; do not query the previous profile's
        // sources while the new one's sync is still in progress.
        plugins_definir_lista(NULL,0);
        plugins_local_perfil(perfis_dono(),perfis_ativo_plugins());
        sync_reaplicar_ajustes();
        // AND THE CONTINUE ROW, which invalidarPerfil() does not reach.
        //
        // invalidarPerfil() only clears the Profile/Stats screen. What rebuilds
        // "Continue watching" is desc_refazer_continuar(), called in just two
        // places: the end of a playback (player.c) and sync.c, under
        // `if (syncprog_aplicar(NULL) > 0)`. And that is where the defect is:
        // progresso.txt holds ALL profiles in a single file, and
        // prog_aplicar_remoto returns 0 when the incoming record is not newer
        // than the one already on disk. Going back to an ALREADY SYNCED profile
        // brings nothing new -> 0 -> the row was never rebuilt and kept showing
        // the previous profile's. Reported by a tester on exp.4: opened on
        // profile 2, switched to 1, and "Continue watching" kept being profile
        // 2's.
        //
        // Here we do NOT ask whether the sync brought anything: the profile
        // changed, and that alone already makes the row on screen the wrong
        // row. The reading itself was always right (prog_ler filters by
        // perfis_ativo()); what was missing was the request to rebuild.
        // The rebuild happens below, after applying the prepared addons.
      }
      // TRAKT AND SIMKL ARE ALSO PER PROFILE. The local link was just one per
      // device and profile 2 kept using profile 1's Trakt — watchlist, history,
      // "continue" and the Trakt rows (owner's report on C9). Here the
      // previous profile's credential leaves memory and this one's enters, or
      // none; the account's, if the profile has one, arrives via sync_iniciar
      // below. When either of the two was or became linked, the rows on screen
      // belong to the wrong profile and the whole home is rebuilt —
      // desc_refazer_continuar only rebuilds "Continue", and the watchlist and
      // the Trakt lists would stay.
      //
      // OUTSIDE the `if` above on purpose: both compare with THEIR OWN profile,
      // not with perfilAntes, and return 0 without touching anything when they
      // are already right.
      { int tk = traktauth_trocar_perfil(perfis_ativo());
        int sk = simklauth_trocar_perfil(perfis_ativo());
        if (sk) simkl_esquecer();
        if (tk || sk) desc_repetir(); }
      cat_trocar_continuar(NULL, 0);
      // The list reading already finished in parallel with the choice. Applying
      // now avoids waiting for the whole sync cycle to use the addon.
      sync_passo((unsigned)agora);
      desc_refazer_continuar();
      sync_iniciar();
      tela = TELA_HOME;
      entrandoPerfil = 1;
      entrandoPerfilEm = agora;
    }
    return;
  }

  // One cycle at a time, and only when the account exists. The step is cheap:
  // with no finished thread it does nothing.
  sync_passo((unsigned)agora);
  if (entrandoPerfil) {
    home_atualizar(dt, agora);
    if (desc_continuar_pronto(perfis_ativo(), addons_versao()) ||
        agora - entrandoPerfilEm >= 9000u)
      entrandoPerfil = 0;
    return;
  }

  // THE NETWORK FOUND PROFILES THAT THE CACHE DID NOT HAVE: ask anyway.
  //
  // app_iniciar already asks this question with the on-disk cache, and that is
  // how it passes on every opening after the first. This second door covers
  // the case the cache does not: the FIRST time the account is used on this
  // device (or the first after a "sign out"), when it is the sync that
  // discovers, seconds later, that two profiles exist. Without it the app
  // would assume profile 1 forever in that first session.
  if (tela == TELA_HOME && !player_aberto() && !detail_aberto() &&
      perfis_precisa_escolher()) {
    tela = TELA_ESCOLHA_PERFIL;
    perfilAntes = perfis_ativo();
    perfilsel_iniciar();
    return;
  }
  // With the Home ready, check and show only notices about current events. The
  // first-open tutorials are not started automatically.
  if (tela == TELA_HOME && homePronta && !player_aberto() && !detail_aberto()) {
    atualizacao_verificar();
#ifndef NV_LEVE
    recomenda_verificar();
#endif
    if (!registro_aberto() && !telemetria_aberto() && !pipintro_aberto()) {
      atualizacao_mostrar_se_houver();
      if (!atualizacao_aberta()) recomenda_mostrar_se_houver();
      if (!atualizacao_aberta() && !recomenda_aberta())
        agendaviso_mostrar_se_houver();
      if (!atualizacao_aberta() && !recomenda_aberta() &&
          !agendaviso_aberto())
        avisos_mostrar_se_houver();
    }
  }

  // This is the automatic cycle — never with the player open: a burst of HTTP in
  // the middle of the video competes for CPU and network with the decoder.
#ifndef NV_LEVE
  if (!player_aberto()) sync_periodico((unsigned)agora);
#endif
  // "CONTINUE WATCHING" GETS STALE (issue #66, "it's not updating"). The row
  // was only rebuilt at startup, on leaving the player and on profile switch;
  // whoever watches on the phone saw the TV stuck on what it had in the
  // morning. Every 10 min on the home, with no player and no detail, only THAT
  // row is rebuilt (desc_refazer_continuar: Trakt playback + history and
  // account progress, on one thread; cat_trocar_continuar only touches it).
  // It is not the whole discovery cycle.
  { static Uint32 ultContinuar;
    if (!ultContinuar) ultContinuar = agora;
    if (tela == TELA_HOME && homePronta && !player_aberto() && !player_mini_ativo() &&
        !detail_aberto() && agora - ultContinuar >= 10u * 60u * 1000u) {
      ultContinuar = agora;
      printf("[home] 10 min na home: refazendo Continuar assistindo\n"); fflush(stdout);
      desc_refazer_continuar();
    } }

  // THE LOCAL LIST MUST SURVIVE THE CATALOG REPUBLISH.
  //
  // cat_definir_tudo clears `naLista` on every item, and discovery calls it
  // several times per cycle. Without this line the saved title appeared for a
  // few seconds and vanished on its own — exactly the defect that
  // contalib_reconciliar had already solved for the account library (its call
  // lives in sync.c, at the end of the cycle; this one needs to be per frame
  // because the local list also changes by the owner's action, and not only
  // when the sync finishes).
  salvos_reconciliar();

  // During verification do not replace the list that the workers consult.
  if (aguardandoFonte != 2) addons_estado();
  trocaDeTituloSeSolicitada();
  marcarAssistidoSeSolicitado();
  if (atomic_load_explicit(&perfilCarga, memory_order_acquire) == 2) {
    PerfilDados snapshot; int sucesso;
    pthread_mutex_lock(&perfilTrava); snapshot=perfilPendente; sucesso=perfilSucesso; pthread_mutex_unlock(&perfilTrava);
    if (sucesso) perfil_definir_dados(&snapshot);
    else if (!trakt_ativo()) perfil_definir_estado(PERFIL_ESTADO_DESCONECTADO,
                                                    "Trakt desconectado. Vincule a conta para ver seu perfil.");
    else perfil_definir_estado(PERFIL_ESTADO_INDISPONIVEL,
                               "Perfil indisponível. O último resumo continua seguro, se houver.");
    atomic_store_explicit(&perfilCarga, 0, memory_order_release);
  }
  if (tela == TELA_PERFIL && perfil_pediu_atualizar()) pedirPerfil();
  // Title chosen in the Saved panel. It hands over the IMDb and not an index:
  // its list includes titles that are NOT in the catalog (they came from the
  // local file, see salvospainel.c), and an index for those does not exist.
  // With no item in the catalog, it asks discovery for the title — the same
  // path that perfil.c and social.c already use for an id that only they know.
  // Actions requested by the notices center: open Saved (recommendation) or the
  // update card. The title (agenda) goes through the contract below.
  { int c = avisos_pediu();
    if (c == AVISOS_ABRIR_SALVOS && !spainel_aberto()) spainel_abrir();
    else if (c == AVISOS_ABRIR_ATUALIZACAO) atualizacao_abrir(); }
  if (!detail_aberto() && !player_aberto()) {
    const char *alvo = spainel_pediu_abrir();
    if (!alvo) alvo = recomenda_pediu_abrir();   // mesmo contrato, outra origem
    if (!alvo) alvo = avisos_pediu_abrir();
    if (!alvo && tela == TELA_AGENDA) alvo = agendaui_pediu_abrir();
    if (!alvo && abrirTeste[0]) { alvo = abrirTeste; abrirTeste[0] = 0; }
    if (alvo && alvo[0]) {
      int k = cat_indice_por_imdb(alvo);
      if (k >= 0) abrirPorIndice(k); else desc_pedir_titulo(alvo);
    }
  }

  if (tela==TELA_HOME) {
    CatItem pessoa;
    if(home_pediu_pessoa_social(&pessoa)) {
      social_abrir(&pessoa);trocarTela(TELA_SOCIAL);
    }
  }
  if (tela==TELA_HOME && home_pediu_social()) {
    trocarTela(TELA_AJUSTES);menu_definir_destino(MENU_AJUSTES);
  }
  // Channels keep opening their schedule from the Home, even without an
  // independent TV Guide tab in the main navigation.
  { char gid[80] = "";
    if (tela == TELA_HOME && home_pediu_guia(gid, sizeof gid)) {
      trocarTela(TELA_GUIA);
      menu_definir_destino(MENU_INICIO);
      if (gid[0]) guia_focar_id(gid);
    } }
  // The addons list was opened FROM Settings, so its Back returns to Settings.
  // Dropping to the home here would make the person redo the whole path just
  // to turn on two addons in a row.
  if (tela == TELA_ADDONS && addonsui_quer_sair()) {
    trocarTela(TELA_AJUSTES); menu_definir_destino(MENU_AJUSTES);
    if (saiuPorCima && sidebar_permitida()) menu_abrir();
    saiuPorCima = 0;
  }
  if (tela == TELA_AJUSTES && ajustes_pediu_addons()) {
    addonsui_abrir();
    trocarTela(TELA_ADDONS);
  }
  if (tela == TELA_AJUSTES && ajustes_pediu_plugins()) {
    addonsui_abrir_plugins();
    trocarTela(TELA_ADDONS);
  }
  if (tela == TELA_AJUSTES && ajustes_pediu_trocar_perfil()) {
    invalidarPerfil();
    tela = TELA_ESCOLHA_PERFIL;
    perfilAntes = perfis_ativo();
    perfilsel_iniciar_gerenciar();
    return;
  }
  int perfilDoMenu = menu_pediu_trocar_perfil();
  if (perfilDoMenu) {
    perfilVoltarTela = tela;
    perfilTrocaPelaBarra = 1;
    perfilAntes = perfis_ativo();
    tela = TELA_ESCOLHA_PERFIL;
    perfilsel_iniciar_trocar_para(perfilDoMenu - 1);
    return;
  }
  if (menu_pediu_gerenciar_perfis()) {
    perfilTrocaPelaBarra = 0;
    perfilAntes = perfis_ativo();
    tela = TELA_ESCOLHA_PERFIL;
    perfilsel_iniciar_gerenciar();
    return;
  }
  if (tela == TELA_AJUSTES && ajustes_pediu_diagnostico()) {
    diagDaHome = 0;
    trocarTela(TELA_DIAGNOSTICO);
  }
  // THE SPEED TEST SHORTCUT (Settings › Diagnóstico, right below the
  // diagnostic): the same screen, already on the test, with no introduction or
  // goal. The request goes BEFORE the switch because it is diagnostico_iniciar
  // that reads it. Back from the result leaves the screen, and diagDaHome = 0
  // returns to Settings.
  if (tela == TELA_AJUSTES && ajustes_pediu_velocidade()) {
    diagDaHome = 0;
    diagnostico_abrir_velocidade();
    trocarTela(TELA_DIAGNOSTICO);
  }
  // The diagnostic is born in Settings; going back should return the person to
  // the same point of the menu so they can check or change the rest of the
  // profile. Opened by the 1.4.2 card (diagDaHome), Back returns to the home,
  // where the person came from.
  if (tela == TELA_DIAGNOSTICO && diagnostico_quer_sair()) {
    if (diagDaHome) {
      trocarTela(TELA_HOME);
      menu_definir_destino(MENU_INICIO);
    } else {
      trocarTela(TELA_AJUSTES);
      menu_definir_destino(MENU_AJUSTES);
    }
    diagDaHome = 0;
  }

  // Outside the home, Back has somewhere to go: the home. Only there does it
  // close the app.
  if (tela != TELA_HOME) {
    int fechar = (tela == TELA_EXPLORAR   && explorar_quer_sair())
              || (tela == TELA_GUIA       && guia_quer_sair())
              || (tela == TELA_BUSCA      && busca_quer_sair())
              || (tela == TELA_DESCOBRIR && discover_quer_sair())
              || (tela == TELA_BIBLIOTECA && biblioteca_quer_sair())
              || (tela == TELA_AGENDA     && agendaui_quer_sair())
              || (tela == TELA_PERFIL      && perfil_quer_sair())
              || (tela == TELA_SOCIAL      && social_quer_sair())
              || (tela == TELA_AJUSTES    && ajustes_quer_sair())
              || (tela == TELA_DIAGNOSTICO && diagnostico_quer_sair());
    if (fechar) {
      // UP on the edge opens the bar over the current screen. Back goes to the Home.
      if (saiuPorCima && sidebar_permitida()) {
        menu_abrir();
      } else {
        trocarTela(TELA_HOME);
        menu_definir_destino(MENU_INICIO);
      }
      saiuPorCima = 0;
    }
  } else if (home_quer_sair()) {
    sair = 1;
  }

  if (menu_mudou_destino()) {
    switch (menu_destino()) {
      case MENU_BUSCAR:     trocarTela(TELA_BUSCA);      break;
      case MENU_DESCUBRIR: trocarTela(TELA_DESCOBRIR); break;
      case MENU_BIBLIOTECA: trocarTela(TELA_BIBLIOTECA); break;
      case MENU_AGENDA:     trocarTela(TELA_AGENDA);     break;
      case MENU_AJUSTES:    trocarTela(TELA_AJUSTES);    break;
      default:              trocarTela(TELA_HOME);       break;
    }
  }
  // Requests to open a title, coming from any screen.
  if (!detail_aberto() && !player_aberto()) {
    int idx = -1;
    HomeItem it;
    if (tela == TELA_HOME && home_pediu_abrir()) {
      if (home_item_focado(&it)) abrirTitulo(&it);
    } else if (tela == TELA_EXPLORAR && explorar_pediu_abrir(&idx)) {
      abrirPorIndice(idx);
    } else if (tela == TELA_HOME && home_pediu_tocar()) {
      // OK on the resume card with "OK on the card" = Resume (issue #93): opens the
      // title's page AND requests playback in the same pass. The page stays
      // open underneath — Back from the player lands on it, as the owner
      // expects.
      if (home_item_focado(&it)) {
        // The episode to play is the one the CARD showed, not the one the detail
        // would guess: for a series the card may announce the NEXT episode
        // (continuar_desenhar swaps S/E for prox_para_item when the seeded one
        // has already finished), and episodioAlvo would arrive at another
        // number — or none, because the episode list has not yet arrived from
        // the network.
        const CatItem *cw = cat_item(it.indice);
        cwTocarT = cwTocarE = 0;
        if (cw && !strcmp(cw->tipo, "series")) {
          ProxSugestao prox;
          cwTocarT = cw->temporada; cwTocarE = cw->episodio;
          if (prox_para_item(cw, cat_episodio(it.indice, 0),
                             cat_n_episodios(it.indice),
                             (long long)time(NULL) * 1000LL, &prox)) {
            cwTocarT = prox.temporada; cwTocarE = prox.episodio;
          }
        }
        abrirTitulo(&it);
        detail_pedir_reproduzir();
      }
    } else if (tela == TELA_BUSCA && busca_pediu_abrir(&idx)) {
      // The search may receive another addon row between the OK and this frame.
      // The requested index is the user's choice; the HomeItem from the last
      // drawing serves only to animate the transition when it is still the same
      // title.
      if (busca_item_focado(&it) && it.indice == idx) {
        const CatItem *c = cat_item(idx);
        if (c) {
          // A new remote batch may have swapped the catalog block since the
          // drawing. Reuse the rectangle, but read current art/texts.
          it.arte = c->backdrop[0] ? c->backdrop : c->poster;
          it.titulo = c->titulo;
          it.genero = c->genero;
          it.meta = c->meta;
          abrirTitulo(&it);
        } else abrirPorIndice(idx);
      } else abrirPorIndice(idx);
    } else if (tela == TELA_DESCOBRIR && discover_pediu_abrir(&idx)) {
      abrirPorIndice(idx);
    } else if (tela == TELA_BIBLIOTECA && biblioteca_pediu_abrir(&idx)) {
      abrirPorIndice(idx);
    } else if (tela == TELA_PERFIL) {
      PerfilDestaque p;
      if (perfil_item_selecionado(&p) && p.id[0]) {
        idx = cat_indice_por_imdb(p.id);
        if (idx >= 0) abrirPorIndice(idx); else desc_pedir_titulo(p.id);
      }
    } else if (tela == TELA_SOCIAL) {
      SocialItemSelecionado s;
      if (social_item_selecionado(&s) && s.imdb[0]) {
        idx=cat_indice_por_imdb(s.imdb);
        if(idx>=0)abrirPorIndice(idx); else desc_pedir_titulo(s.imdb);
      }
    }
  }

  // Detail buttons: the one that knows a player and a library exist is the
  // router, not the detail screen.
  if (detail_aberto()) {
    // Play without choosing = automatic mode: the stream_automatico rule (4K Dolby
    // Vision MP4 first, otherwise the first in the list) decides on its own.
    // With no list, the player opens without video instead of not opening — the
    // screen saying there is no source is better than a button that seems not to
    // respond.
    // When opening a title, ask for the sources RIGHT AWAY — the search takes
    // seconds, and waiting for the user to press Play before starting would make
    // the first playback seem stuck.
    // The trigger is the ID, not the title's index. With the index, changing
    // EPISODE did not repeat the search and the list stayed that of the previous
    // episode — a half fix would be worse than none, because the screen would
    // show one episode's sources under another's name.
    // AND AGAIN WHEN THE ADDON LIST CHANGES. Measured on C9 (20/09/2026): the
    // title opened 3 s after startup queried the package's 4 addons ("total 0"),
    // the account's list arrived at 5 s with 12, and nobody repeated the query —
    // the sources sheet stayed empty until switching titles.
    { static char ultimoAlvo[32] = "";
      static unsigned ultimaVersao = 0, ultimaVersaoPlugins = 0;
      int i = detail_indice();
      const CatItem *ci = cat_item(i);
      char alvo[32];
      idDoAlvo(ci, alvo, sizeof alvo);
      if (!player_aberto() && aguardandoFonte != 2 && ci && ci->imdb[0] &&
          (strcmp(alvo, ultimoAlvo) || (detail_aberto() &&
            (ultimaVersao != addons_versao() || ultimaVersaoPlugins != plugins_versao())))) {
        if (!strcmp(alvo, ultimoAlvo)) printf("[addons] lista mudou: refazendo a busca de fontes de %s\n", alvo);
        snprintf(ultimoAlvo, sizeof ultimoAlvo, "%s", alvo);
        ultimaVersao = addons_versao();
        ultimaVersaoPlugins = plugins_versao();
        { stream_definir_alvo(alvo); addons_buscar(alvo, ci->tipo); }
        // Episodes of the open title, in the season where the owner stopped. They come
        // from the network on the spot: keeping the episode list of 40 titles in
        // the package would go stale with every new season.
        // On a MOVIE the same thread fetches /meta/movie when the catalog does
        // not have the cast yet: that is where the page's actors, director and
        // genres come from.
        // Uncertain type ("anime" from AIOMetadata) as well: it is /meta that says
        // whether it is a series, even when the catalog already brought the cast.
        if (!strcmp(ci->tipo, "series") || strcmp(ci->tipo, "movie") ||
            ci->nElenco == 0) desc_episodios(i, ci->temporadaFonte);
        // OpenSubtitles subtitles along with it: there are dozens per title and the
        // search takes seconds. Requesting only when the owner opens the tracks
        // sheet would make him wait staring at an empty list.
        addons_buscar_legendas(alvo, ci->tipo);
      } }
    // "Watch from the start" (issue #46) follows the SAME path as the primary;
    // the only difference is the resume lock, armed after the episode becomes
    // definitive — player_do_inicio survives late re-calls of
    // player_definir_episodio.
    int doInicio = detail_pediu_do_inicio();
    if ((detail_pediu_reproduzir() || doInicio) && aguardandoFonte != 2) {
      // The screen opens NOW, in the "opening source" state, and the choice
      // happens afterwards. Choosing first would leave the button unresponsive
      // for seconds, and choosing without verifying delivered the debrid's
      // notice video — which plays normally and therefore passes for success.
      const CatItem *ci = cat_item(detail_indice());
      limparFonteVOD();
      player_abrir(detail_indice(), NULL);
      episodioDoDetalhe();
      // Direct CW (issue #93): the episode the card announced takes precedence
      // over what episodioAlvo resolved — it is the only faithful copy of the
      // "S/E of the card" when the episode list is still on its way.
      if (cwTocarT > 0 && cwTocarE > 0) {
        player_definir_episodio(cwTocarT, cwTocarE);
        cwTocarT = cwTocarE = 0;
      }
      if (doInicio) player_do_inicio();
      // The episode only becomes definitive AFTER the player opens. Always redo
      // the subtitle request at this point; the prefetch search may have started
      // on the previously focused episode and the worker now switches to the
      // most recent request without publishing stale results.
      if (ci && ci->imdb[0]) {
        char alvoLeg[64]; alvoPlayer(alvoLeg, sizeof alvoLeg);
        addons_buscar_legendas(alvoLeg, ci->tipo);
      }
      // RENEWS BY AGE **AND BY OWNER** (issue #101).
      //
      // The target also changed: it used to be idDoAlvo(), the episode IN FOCUS
      // on the page, and the one that plays is not always that — "Resume" and
      // the Continue watching card open another episode (cwTocar/
      // episodioDoDetalhe, right above), and the search went out for an id
      // different from the one about to play. alvoPlayer reads the episode
      // already definitive, after player_abrir.
      //
      // And the condition stopped being just the clock: the list could be 3 s
      // old and belong to the previous episode, and then nothing redid it. Age
      // covers the signed link that expires; the owner covers the wrong
      // episode. They are two different things.
      { char alvoP[64]; alvoPlayer(alvoP, sizeof alvoP);
        if (ci && ci->imdb[0] && alvoP[0] &&
            (stream_idade_ms() > NV_LINK_VALIDO_MS || !stream_lista_do_alvo(alvoP))) {
          printf("fonte: lista com %ums%s, renovando (%s)\n",
                 (unsigned)stream_idade_ms(),
                 stream_lista_do_alvo(alvoP) ? "" : " e de outro alvo", alvoP);
          stream_definir_alvo(alvoP);
          addons_buscar(alvoP, ci->tipo);
        } }
      aguardandoFonte = 1;
    }
    if (detail_pediu_marcar()) {
      // Toggles on Trakt AND on the local mirror. The starting state comes from
      // ci->naLista, which discovery filled with the real watchlist; without it
      // the button would add again a title that was already there.
      int i = detail_indice();
      const CatItem *c = cat_item(i);
      // THE INTENT IS CAPTURED BEFORE ANY WRITE, and the three writes use the SAME
      // value. Before, each line re-read `c->naLista`, and the second one
      // already read the field that the first had changed — the "+" sent Trakt
      // the opposite of what it wrote to the local mirror whenever the order
      // changed. It is the same discipline that ctxmenu.c already applies (and
      // that the contract test enforces there).
      int entrar = c ? !c->naLista : 0;
      biblioteca_alternar_lista(i);
      // LOCAL ALWAYS, and first. It is the only destination that survives closing
      // the app without depending on any account; see salvos.h. Without this,
      // someone with no Trakt linked pressed "+" and saved nothing.
      if (c) salvos_definir(c, entrar);
      // TRAKT ONLY IF THE PERSON ASKED. The choice comes from the first-time
      // explainer and continues in Settings › Interface e conta ("Onde o +
      // salva", i.e. "Where + saves"). The default is on, so for anyone who
      // already used the app nothing changes.
      if (c && c->imdb[0] && ajustes_salvos_no_trakt())
        trakt_watchlist(c->imdb, entrar);
      // SIMKL, by the same criterion (issue #110). With no link nothing goes out and
      // the log says so — the Library and the Saved panel say "Vincule o Simkl
      // em Ajustes" (Link Simkl in Settings) (simkl.h), and the title stayed on
      // this TV's list anyway.
      if (c && c->imdb[0] && ajustes_salvos_no_simkl()) {
        if (!simkl_ativo()) printf("[simkl] + sem vinculo: so na lista desta TV\n");
        else simkl_lista_tipo(c->imdb, c->tipo, entrar);
      }
      if (c) cat_definir_na_lista(i, entrar);
    }
    if (detail_pediu_fontes()) {
      // The remembered one is located BEFORE opening, so the sheet already draws
      // the mark on the first frame. It is just a scan of the in-memory list.
      char base[24];
      idBaseDoTitulo(base, sizeof base);
      stream_preferir(base[0] ? fontepref_escolher(base) : -1);
      abrirFontesDoTitulo();
    }
  }
  // Choosing a source in the sheet starts ITS playback. Switching sources with
  // the player already open also applies: it closes the current session and
  // opens on the new one, otherwise two would be stuck on the same pipeline.
  // The search triggered by Play has finished: now it VERIFIES the sources, in
  // order, until it finds one that leads to the file — and only then turns on
  // the video.
  if (aguardandoFonte == 1 &&
      (addons_estado() != ADD_BUSCANDO || stream_n() > 0)) {
    unsigned geracao = novaGeracaoFonte();
    aguardandoFonte = 2;
    fontePedidoGeracao = geracao;
    limparFontePendente();
    fonteEscolhida = -2;
    if (player_id_canal()[0]) {
      // Channel: each candidate's playlist is checked in parallel (it costs half a
      // second per dead source) and the first LIVE one enters, in the addon's
      // order. Without this the first on the list entered unchecked, and each
      // dead one cost the 12 s of the watchdog below — measured: 12, 24, 36, 48,
      // 60 s on a channel with six dead ones, almost two minutes until playing.
      //
      // No live one is NOT a reason to give up: it may have been network
      // slowness, and the first on the list with the usual watchdog is better
      // than an error screen. Hence the fallback.
      if (xtream_e_id(player_id_canal())) {
        fonteEscolhida = resolverCanalXtream();
        canalFontePrazo = CANAL_FONTE_PRAZO_MS;
      } else if (stalker_e_id(player_id_canal())) {
        // ONE source, and it was just born: there is no list to check nor ranking
        // to apply. create_link blocks for hundreds of ms, so it captures the id
        // and keeps the network off the drawing thread. No `return` on purpose —
        // what turns on the video is the block below, the same as the other
        // paths.
        if (pedirFonteJob(FJOB_STALKER, geracao, player_id_canal(), 0) < 0)
          fonteEscolhida = -1;
        canalFontePrazo = CANAL_FONTE_PRAZO_MS;
      } else {
        int r = pedirFonteJob(FJOB_CANAL, geracao, NULL, 0);
        if (r < 0) fonteEscolhida = stream_automatico();
        canalFontePrazo = CANAL_FONTE_PRAZO_MS;
      }
      canalFonteDesde = SDL_GetTicks();
    } else {
      // THIS TITLE'S REMEMBERED SOURCE GOES TO THE FRONT OF THE QUEUE (issues
      // #56/#57).
      //
      // HERE and not in the button: the list only exists after the addons have
      // answered, and this is the only point that ALL the paths asking for a
      // source pass through — Play/Resume from the detail, "watch from the
      // start", switching episodes in the sheet, and the automatic next episode.
      // A single place is what keeps the fix from working on three screens and
      // being missing on the fourth.
      //
      // Nothing remembered returns -1, stream_preferir(-1) turns it off, and the
      // verification runs exactly as it did before. Whoever never opened the
      // sources sheet sees no difference at all.
      char base[24];
      int lembrada;
      idBaseDoTitulo(base, sizeof base);
      lembrada = base[0] ? fontepref_escolher(base) : -1;
      stream_preferir(lembrada);
      // THE PERSON CHOOSES, when they asked for that in Settings.
      //
      // The sheet opens HERE and not in the button for the same reason the
      // remembered source is applied here: before this line the list does not
      // exist — the addons have just answered. Opening on the button would show
      // an empty sheet.
      //
      // The channel branch is left out on purpose (it is in the `if` above): a
      // sheet between one zap and the next is the opposite of what is wanted
      // from live TV, and there the choice is already made by the playlist that
      // answers.
      //
      // ISSUE #62: WITH "CHOOSE THE SOURCE ON PLAY" ON, "RESUME" OPENED THE SHEET
      // AGAIN. The person had already chosen this title's source in the sheet —
      // and the choice is stored (fontepref) and present in the current list.
      // Asking again is what the reporter called "the old bug": the setting
      // wants the PERSON to choose, and they did. It only asks when there is no
      // remembered choice that fits this list; switching source stays one hold
      // away (episode menu, hold on the primary button).
      if (ajustes_fonte_manual() && stream_n() > 0 && lembrada < 0) {
        aguardandoFonte = 0;
        folhaParaTocar = 1;
        abrirFontesDoTitulo();
      } else if (pedirFonteJob(FJOB_ADDON, geracao, NULL, 0) < 0) {
        aguardandoFonte = 0; player_erro_fonte();
      }
    }
  }
  if (aguardandoFonte == 2 && fonteEscolhida != -2) {
    const Stream *s = fonteEscolhida >= 0 ? stream_item(fonteEscolhida) : NULL;
    aguardandoFonte = 0;
    printf("automatico (verificado): %s\n", s ? s->rotulo : "(nenhuma fonte serve)");
    // The HDR/DV assertion goes BEFORE play: it is what the ACB bind describes to
    // tv.display. Without this the C9 shows everything mapped to SDR.
    if (s) video_definir_dv(s->dolbyVision);
    if (s) video_definir_cabecalhos(s->cabecalhos);
    // Announces the CONTAINER by the same path: it is what spares the Matroska
    // probe on a file that would never have such a header.
    if (s) video_definir_mp4(s->mp4 || strstr(s->url, ".mp4") != NULL);
    marco(s ? "fonte escolhida" : "nenhuma fonte serve");
    // No source, and a debrid refused the ACCOUNT (403 for plan/limit, record
    // 1541): says which in the log, which is where "the addon had none" is
    // separated from "TorBox did not allow it". See debrid_recusa in debrid.h.
    if (!s) { char rec[64];
      if (debrid_recusa(rec, sizeof rec)) printf("[fonte] o debrid recusou (%s)\n", rec); }
    // PiP counts as a live session: the zap inside the thumbnail depends on this
    // source arriving — with the old guard it would be discarded.
    if ((player_aberto() || player_mini_ativo()) && !player_quer_sair()) {
      stream_definir_atual(fonteEscolhida);
      if (s) {
        player_definir_fonte(s->url);
        // It played from another source, but a debrid service was left out because
        // of an account without a plan: says so once per session, blocking
        // nothing.
        { int novo = debrid_sem_plano_novo();
          if (novo) player_toast(i18n(debrid_sem_plano_frase(novo)), 7000); }
        if (!player_id_canal()[0]) {
          fonteVODAutomatica = 1;
          fonteVODTentativas++;
          fonteVODDesde = SDL_GetTicks();
        }
        // Armed only in a channel session: the index starts answering to the
        // dead-source watchdog until the list ends or the channel changes.
        if (player_id_canal()[0]) { canalFonteIdx = fonteEscolhida; canalFonteDesde = SDL_GetTicks(); }
      }
      // "FIRST ON THE LIST" CHECKS ONLY ONE (issue #130), so a check that fails
      // counts as one attempt of the same budget as the playback that stalls:
      // the next on the list is only checked if it still fits in "Another
      // source if it fails". In "Best source" mode the check has already gone
      // through its queue, and here it is an error as it always was.
      else if (!player_id_canal()[0] && ajustes_fonte_primeira() &&
               ++fonteVODTentativas < VOD_FONTE_MAX_TENTATIVAS &&
               stream_automatico() >= 0) {
        printf("[fonte] primeira da lista nao serviu; conferindo a seguinte (%d/%d)\n",
               fonteVODTentativas + 1, VOD_FONTE_MAX_TENTATIVAS);
        (void)pedirProximaFonteVOD();
      }
      else { limparFonteVOD(); erroSemFonte(); }
    }
  }

  // A channel source that does not open (upstream dead on the proxy) cannot
  // leave the owner staring at "loading" forever: when the deadline passes or
  // the source failed, the next one enters in the ADDON'S ORDER — its order is
  // its ranking. It applies in the PiP too: the thumbnail with a dead source
  // tries the next.
  // THE ERROR CARD GOES AWAY IF THE VIDEO STARTED MOVING AGAIN — and this runs
  // EVERY frame with the player open, OUTSIDE the channel watchdog below.
  //
  // The first version of this fix (41962e1) lived inside the watchdog, which
  // only runs while canalFonteIdx >= 0. With a single source, the watchdog
  // declares it dead, shows the error, sets canalFonteIdx = -1 and LEAVES THE
  // LOOP — and the fix left with it. MEASURED on C9 on 18/09 with the owner on
  // the remote: loadCompleted at 596 s, first buffer at 622 s (26 s later),
  // "voltou a entregar" (started delivering again) = 0 times in the log, card on
  // screen with audio and currentTime moving behind it.
  //
  // Now the condition is just "the player is open, flagged an error, and the
  // pipeline is delivering". Whatever delivers refutes the card, channel or
  // movie.
  //
  // AND THE VIDEO MUST BE FROM THIS SESSION. MEASURED in record 1518 (webOS
  // 1.4.0): the search ended in "nenhuma fonte serve" (no source works) — no
  // video open — and in the same frame the card went away with "buffer 5596.0s".
  // The buffer belonged to the shared pipeline (the detail's HLS trailer had
  // just played), not to any player source. Without player_tem_video() the
  // person was left on a black screen with no error and no source.
  if ((player_aberto() || player_mini_ativo()) && player_fonte_falhou() &&
      player_tem_video() && video_buffer_fim() > 0.5 && !video_falhou()) {
    printf("[player] a fonte voltou a entregar (buffer %.1fs): tirando o erro da tela\n",
           video_buffer_fim());
    fflush(stdout);
    player_limpar_erro_fonte();
    canalFonteDesde = SDL_GetTicks();
  }
  if (canalFonteIdx >= 0 && (player_aberto() || player_mini_ativo()) &&
      !player_quer_sair() && player_id_canal()[0]) {
    // STALLING AFTER OPENING COUNTS AS DEAD, and without this it did not count.
    //
    // The deadline above only runs while player_carregando(), which is
    // `esperandoFonte || (comVideo && !video_pronto())` — after loadCompleted it
    // is 0 and the deadline branch dies with it. A source that opens and stops
    // delivering midway (upstream dropping, a channel link that expires) does
    // not fire `paused` or an error: it is a frozen image with video_falhou() at
    // 0 forever, and the watchdog was looking the other way.
    //
    // video_bufferando_ms() is the uMS's bufferingStart/bufferingEnd pair, which
    // video.c already received and only logged to a marker.
    // OPENING SLOWLY IS NOT DYING. MEASURED on C9 on 18/09 (Meu Futebol, live
    // HLS at 5.8 Mbps): the pipeline filled 39 s of buffer in ~10 s and ONLY
    // THEN sat stopped for another 10 s before the first frame — 20 s from the
    // chosen source to "hdr do pipeline". The 12 s deadline declared the source
    // dead, showed the error card, and the "started delivering again" fix took
    // the card away right after: an error on screen for a source that had been
    // downloading the whole time. A buffer that FILLS is proof of life; the
    // short deadline only applies while nothing has arrived. With data and no
    // frame, the long ceiling applies — the uMS that swallows 39 s and does not
    // play in 45 s is truly stuck.
    Uint32 desde = SDL_GetTicks() - canalFonteDesde;
    int morta = player_fonte_falhou() || video_falhou() ||
        (player_carregando() && desde > canalFontePrazo && video_buffer_fim() <= 0.5) ||
        (player_carregando() && desde > CANAL_ABRE_TETO_MS) ||
        video_bufferando_ms() > CANAL_TRAVA_MS;
    if (morta) {
      int prox = stream_canal_proxima(canalFonteIdx);
      const Stream *s;
      // STALKER PORTAL: there is no "next source" — each channel has only one, and
      // what dies is not the channel, it is the LINK, which lasts minutes.
      // Advancing the index here would fall straight into the give-up branch, so
      // the fix is to ask for a new link for the SAME channel.
      //
      // With a ceiling: `stalkerTentativas` keeps a portal that is down from
      // turning into a create_link loop every 12 s forever. The ceiling resets
      // when the channel changes (canalFonteIdx = -1 in tocarCanal).
      if (stalker_e_id(player_id_canal())) {
        if (stalkerRenovando) return;
        if (stalkerTentativas < CANAL_STALKER_TENTATIVAS) {
          unsigned geracao = novaGeracaoFonte();
          fontePedidoGeracao = geracao;
          fonteEscolhida = -2;
          stalkerRenovando = 1;
          if (pedirFonteJob(FJOB_STALKER, geracao, player_id_canal(), 1) >= 0) {
          // The response is applied in the block above after the join. Meanwhile,
          // the watchdog does not fire another request in parallel.
          canalFonteIdx = -2;
          canalFonteDesde = SDL_GetTicks();
          printf("[stalker] link do canal expirou; renovando (%d/%d)\n",
                 stalkerTentativas + 1, CANAL_STALKER_TENTATIVAS);
          return;
          }
          stalkerRenovando = 0;
        }
        {
          canalFonteIdx = -1;
          if (player_mini_ativo()) player_fechar_mini();
          else player_erro_fonte();
        }
        return;
      }
      // THE SAME URL AGAIN IS NOT "NEXT". MEASURED on C9 on 19/09 (Fenix TV, a
      // channel with 4 sources, two with the same proxy url): the source stalled
      // for 12 s at 600 kbps, the watchdog declared it dead and the "next" was
      // the same url — it reloaded the same slow stream and stalled again. It
      // skips the repeated ones; the list stays in the addon's order.
      while (prox >= 0 && prox < stream_n()) {
        const Stream *cand = stream_item(prox), *atual = stream_item(canalFonteIdx);
        if (!cand || !atual || strcmp(cand->url, atual->url) != 0) break;
        prox = stream_canal_proxima(prox);
      }
      s = (prox >= 0 && prox < stream_n()) ? stream_item(prox) : NULL;
      if (s) {
        printf("[guia] fonte %d nao abriu; tentando %d\n", canalFonteIdx, prox);
        marco("canal: fonte morta, proxima");
        stream_definir_atual(prox);
        canalFonteIdx = prox; canalFonteDesde = SDL_GetTicks();
        // Deadline by the class of the NEXT one, not by "the list already failed
        // once": with all of them mute, the short one killed the 4K that opens in
        // 11.8 s (25/09).
        canalFontePrazo = stream_canal_prazo_longo(prox)
                            ? CANAL_FONTE_PRAZO_MS : CANAL_FONTE_PRAZO_MUDA_MS;
        player_definir_fonte(s->url);
      } else {
        canalFonteIdx = -1;
        // No more sources in the list: on full screen it becomes the usual error; in
        // the PiP the thumbnail dies quietly instead of holding on to a dead frame.
        if (player_mini_ativo()) player_fechar_mini();
        else player_erro_fonte();
      }
    }
  }

  tentarProximaFonteVOD();
  processarTorrentJob();

  int fonte;
  if (aguardandoFonte != 2 && stream_folha_escolheu(&fonte)) {
    const Stream *s = stream_item(fonte);
    folhaParaTocar = 0;
    printf("fonte escolhida: %s\n", s ? s->rotulo : "?");
    // SAVE THE CHOICE, and ONLY the manual one. What the automatic mode picks does
    // not become a preference: whoever never opened this sheet keeps the scoring
    // rule forever, which is the condition for not breaking the app for someone
    // who never chose anything.
    if (s) {
      char base[24];
      idBaseDoTitulo(base, sizeof base);
      if (base[0]) fontepref_guardar(base, s);
      // THE SHEET'S MARK FOLLOWS THE NEW CHOICE. Without this line, reopening the
      // sheet right after switching sources would show "Sua escolha anterior"
      // (Your previous choice) on the old source — the screen contradicting what
      // the person just did.
      stream_preferir(fonte);
    }
    if (s) video_definir_dv(s->dolbyVision);
    if (s) video_definir_cabecalhos(s->cabecalhos);
    if (s) {
      aguardandoFonte=0;
      limparFonteVOD();
      int titulo=player_aberto()?player_indice():detail_indice(), t=0,e=0;
      if (player_aberto()) { player_episodio_atual(&t,&e); player_encerrar(); }
      else detail_ep_foco(&t,&e);
      player_abrir(titulo,NULL);
      player_definir_episodio(t,e);
      stream_definir_atual(fonte);
      // Any new choice invalidates the response of a previous torrent.
      torrentSessao++;
      if (!s->url[0] && s->infoHash[0]) {
        pedirTorrentEscolhido(fonte);
      } else {
        player_definir_fonte(s->url);
        // SOURCE THAT THE ADDON MARKS AS NOT CACHED ("⏳", "[TB download]"):
        // playing the link is what makes the service download, and what the addon
        // returns while it downloads is a ~8 s notice clip (records 1136, 2191,
        // 2501). The clip closes the player with nothing on screen; the notice
        // says what is happening and what to do.
        if (s->foraCache)
          player_toast(i18n("Fonte fora do cache: o debrid começa a baixar. Se tocar um aviso curto, tente de novo em alguns minutos."), 9000);
      }
      // A manual choice on a channel also enters the watchdog: a live source
      // picked by hand can die just the same.
      if (player_id_canal()[0]) { canalFonteIdx = fonte; canalFonteDesde = SDL_GetTicks(); }
    }
  }
  if (aguardandoFonte != 2 && player_pediu_fontes()) {
    char base[24];
    idBaseDoTitulo(base, sizeof base);
    stream_preferir(base[0] ? fontepref_escolher(base) : -1);
    abrirFontesDoTitulo();
  }

  // CHANNEL CHOSEN IN THE GUIDE — full screen or strip, same action: plays
// directly.
  { CatItem it;
    if (aguardandoFonte != 2 && guia_pediu_canal(&it)) tocarCanal(&it); }
  // THE GUIDE PREVIEW is a "mini in the guide" player session: same source
  // search, same watchdog, and OK on it afterwards only makes the window grow.
  { CatItem it;
    if (aguardandoFonte != 2 && guia_pediu_preview(&it)) {
      float x, y, w, h;
      guia_preview_rect(&x, &y, &w, &h);
      player_mini_no_guia(x, y, w, h);
      player_manter_mini();
      tocarCanal(&it);
    } }
  if (guia_pediu_parar_preview() && player_mini_no_guia_ativo()) player_fechar_mini();
  // OK on the channel already playing in the preview: grows to full screen,
  // WITHOUT loading.
  if (guia_pediu_restaurar() && player_mini_no_guia_ativo()) {
    player_restaurar();
    printf("[guia] preview -> tela cheia no mesmo fluxo\n");
    fflush(stdout);
  }
  // Blue on the mini guide strip: the full guide, with the channel in the
  // preview.
  if (guia_pediu_guia_cheio() && player_aberto() && player_id_canal()[0]) guiaComCanalNoAr();
  // Preview session with no guide on screen (it left by a path that did not go
  // through the guide's sair()): it must not keep playing hidden.
  if (player_mini_no_guia_ativo() && !player_janela_animando(NULL, NULL, NULL, NULL) &&
      (tela != TELA_GUIA || !guia_aberta()))
    player_fechar_mini();

  // CH+/- WITH A CHANNEL ON AIR: zap in the guide's order. The list may not have
  // been loaded yet (guide never opened this session): the first key triggers
  // the load and changes nothing, the next one already zaps.
  { int dir = player_pediu_zap();
    if (dir && player_aberto() && aguardandoFonte != 2) {
      const char *id = player_id_canal();
      CatItem it;
      if (id[0] && guia_zap(id, dir, &it)) tocarCanal(&it);
      else guia_carregar();
    } }

  // DOWN/BLUE WITH A CHANNEL ON AIR: the guide overlay opens focused on the
  // channel that is playing. player_id_canal is the id frozen at open time — the
  // index in the catalog may already have been remapped by a discovery
  // republish.
  if (player_pediu_guia() && player_aberto()) {
    const char *id = player_id_canal();
    guia_overlay_abrir();
    if (id[0]) guia_focar_id(id);
  }
  if (aguardandoFonte != 2 && stream_folha_recarregar()) {
    if (player_aberto()) buscarParaPlayer();
    else {
      const CatItem *ci=cat_item(detail_indice()); char id[64];
      idDoAlvo(ci,id,sizeof id);
      if (ci) { stream_definir_alvo(id); addons_buscar(id,ci->tipo); }
    }
  }
  { int t,e;
    if (aguardandoFonte != 2 && episodios_escolheu(&t,&e) && player_aberto()) {
      int titulo=player_indice();
      player_encerrar(); player_abrir(titulo,NULL);
      player_definir_episodio(t,e);
      marco("buscando fontes"); buscarParaPlayer(); aguardandoFonte=1;
    }
  }
  { int t,e;
    if (aguardandoFonte != 2 && player_pediu_proximo(&t,&e) && player_aberto()) {
      int titulo=player_indice();
      player_encerrar(); player_abrir(titulo,NULL); player_definir_episodio(t,e);
      marco("proximo episodio: buscando fontes"); buscarParaPlayer(); aguardandoFonte=1;
    }
  }
  episodios_atualizar(dt);
  // The player returns 1 for the audio column and 2 for the subtitle column.
  { int q = player_pediu_faixas();
    if (q) faixas_abrir_em(q == 2 ? 1 : 0); }
  faixas_atualizar(dt, agora);
  stream_folha_atualizar(dt, agora);
  // SHEET CLOSED WITHOUT CHOOSING, with the player waiting for it. Back on the
  // sheet is "I give up", not "try on your own": opening the source the person
  // just refused would contradict the gesture. The player shows the source
  // error, which already has an exit through the same key.
  if (folhaParaTocar && !stream_folha_aberta()) {
    folhaParaTocar = 0;
    if (player_aberto()) player_erro_fonte();
  }

  // LEAVING THE PLAYER MAY REQUIRE REBUILDING "CONTINUE WATCHING".
  //
  // Report: "I watch a movie or episode, leave the player, and the title only
  // shows up in Continue watching after I close and reopen the app".
  // Absolutely right: the progress is saved right away, but the ROW is built
  // during discovery (montarContinuar), and nothing rebuilt it on exit.
  //
  // WHY desc_repetir() AND NOT A CHEAP REBUILD, which was my first reflex:
  // montarContinuar calls the network (trakt_continuar, trakt_enfeitar_lote)
  // and uses `static` buffers of the discovery thread — calling it from here
  // would be blocking I/O on the drawing thread AND a race with that thread.
  // desc_repetir() is already the house's answer to "this row needs to be
  // rebuilt": ajustes.c uses it when the SOURCE of Continue watching changes,
  // which is the same problem.
  //
  // ONLY WHEN THE TITLE IS NOT THERE. Continuing something already in the row
  // is the common case, and there nothing moved — paying a whole cycle (~20 s
  // on this TV) on every exit from the player would charge the common case the
  // price of the rare one.
  // BACK ON A CHANNEL OPENED FROM THE GUIDE: the video shrinks to the guide
  // preview, immediately (without waiting for the player UI fade) and without
  // reloading. The corner PiP stays for channels opened outside the guide.
  if (player_quer_sair() && player_minimizavel() && tela == TELA_GUIA && guia_aberta())
    guiaComCanalNoAr();
  if (player_quer_sair() && !player_aberto()) {
    if (player_minimizavel()) {
      // LIVE CHANNEL leaves to PiP: the stream stays in a corner of the screen
      // instead of dying. The path below is the one for movies/series — progress
      // to save and nothing to keep going in the corner.
      //
      // The FIRST time it asks: the thumbnail already opens behind the card, and
      // the person decides while seeing it work — "keep in the corner" or "close
      // the video". The choice is saved (pipintro.c).
      int d = pipintro_decisao();
      if (d < 0) { player_minimizar(); pipintro_abrir(); }
      else if (d) player_minimizar();
      else player_encerrar();
    } else {
    int idx = player_indice();
    const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
    int naFileira = 0;
    if (ci && ci->imdb[0]) {
      int r;
      for (r = 0; r < cat_n_fileiras() && !naFileira; r++) {
        const CatFileira *f = cat_fileira(r);
        if (!f || strcmp(f->chave, "continue_watching")) continue;
        { int k;
          for (k = 0; k < f->n; k++) {
            const CatItem *it = cat_item(f->ini + k);
            if (it && !strcmp(it->imdb, ci->imdb)) { naFileira = 1; break; }
          } }
      }
      if (!naFileira) {
        printf("[home] %s nao estava em Continuar assistindo: refazendo\n",
               ci->imdb);
        fflush(stdout);
        desc_repetir();
      }
    }
    player_encerrar();
    }
  }

  player_atualizar(dt, agora);
  detail_atualizar(dt, agora);
  menu_atualizar(dt, agora);
  // The title page left from ABOVE; the bar comes in when the exit spring has
  // finished and the screen below is the owner of focus again.
  if (!detail_aberto() && detail_pediu_menu() && sidebar_permitida() &&
      !menu_aberto()) {
    menu_abrir();
    saiuPorCima = 0;
  }
  // POST-PLAYBACK. The next episode reopens the source search with the new id;
  // the related title leaves the player and opens the detail, which is where
  // the owner chooses whether he really wants to watch it.
  { int t = 0, e = 0;
    if (aguardandoFonte != 2 && posplay_pediu_episodio(&t, &e) && player_aberto()) {
      // THE SAME PATH as the player's next-episode button, right above, and not a
      // shortcut of its own.
      //
      // This block had a short path (composing the id by hand and calling
      // addons_buscar) that NEVER ran: posplay_evento zeroed the request when
      // closing the panel, and only the fix in posplay.c opened this gate. Once
      // opened, three things the shortcut did not do started to matter:
      //
      //   - player_encerrar SAVES the progress of the episode that just ended.
      //     Without it, binge-watching never marked anything as watched.
      //   - player_definir_episodio updates epT/epE, the bar's label and the
      //     intro markers. Without it the player kept saying it was on the
      //     previous episode, and the next player_encerrar would write the NEW
      //     episode's progress over the OLD one.
      //   - buscarParaPlayer requests SUBTITLES too, and composes the id via
      //     alvoPlayer (which already cuts at ':' — what the shortcut
      //     reimplemented by hand).
      int titulo = player_indice();
      player_encerrar();
      player_abrir(titulo, NULL);
      player_definir_episodio(t, e);
      // AFTER player_definir_episodio, and the order is the fix for a bug that
      // only exists in the reversed order: definir_episodio resumes the position
      // when the requested episode IS the one the item points to. Pointing before
      // would make the NEW episode inherit the progress of the one that ended —
      // whoever pressed OK at 85% would start the next one at 85%.
      //
      // Pointing, however, has to happen: it is from ci->temporada/ci->episodio
      // that the next post-playback finds out which episode to offer.
      cat_apontar_episodio(titulo, t, e);
      marco("posplay: proximo episodio");
      buscarParaPlayer();
      aguardandoFonte = 1;
    } }
  { int i = posplay_pediu_titulo();
    if (i >= 0) {
      const CatItem *ci = cat_item(i);
      HomeItem it;
      player_encerrar();
      memset(&it, 0, sizeof it);
      it.indice = i;
      it.rect = (GfxRect){ NV_TELA_W * 0.5f - 124.0f, NV_TELA_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.arte   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.titulo = ci ? ci->titulo : NULL;
      it.genero = ci ? ci->genero : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_abrir(&it);
    } }

  vertudo_atualizar(dt, agora);
  // The guide publishes the load thread and pumps the EPG even when closed —
  // cheap, and it is what lets the CH+/- zap respond on the second key instead
  // of the twentieth. With the player on a channel, epg_passo feeds the "now"
  // banner.
  guia_atualizar(dt, agora);
  if (player_aberto()) epg_passo();
  ctx_atualizar(dt, agora);
  { int i = ctx_pediu_detalhes();
    if (i >= 0) {
      const CatItem *ci = cat_item(i);
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.indice = i;
      it.rect = (GfxRect){ NV_TELA_W * 0.5f - 124.0f, NV_TELA_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.arte   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.titulo = ci ? ci->titulo : NULL;
      it.genero = ci ? ci->genero : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_abrir(&it);
    } }
  // Title chosen in the grid: opens the detail, as if it had come from the home.
  { int idx = vertudo_pediu_abrir();
    if (idx >= 0) {
      const CatItem *ci = cat_item(idx);
      // The grid has no origin rectangle for the transition to grow from: the card
      // stays on the screen that is leaving. It enters centered, poster-sized —
      // the detail covers the screen right after anyway.
      HomeItem it;
      memset(&it, 0, sizeof it);
      it.indice = idx;
      it.rect = (GfxRect){ NV_TELA_W * 0.5f - 124.0f, NV_TELA_H * 0.5f - 186.0f,
                           248.0f, 372.0f };
      it.arte   = ci ? (ci->poster[0] ? ci->poster : ci->backdrop) : NULL;
      it.titulo = ci ? ci->titulo : NULL;
      it.genero = ci ? ci->genero : NULL;
      it.meta   = ci ? ci->meta : NULL;
      detail_abrir(&it);
    } }
  switch (tela) {
    case TELA_EXPLORAR:   explorar_atualizar(dt, agora);   break;
    case TELA_BUSCA:      busca_atualizar(dt, agora);      break;
    case TELA_DESCOBRIR: discover_atualizar(dt, agora); break;
    case TELA_BIBLIOTECA: biblioteca_atualizar(dt, agora); break;
    case TELA_AGENDA:     agendaui_atualizar(dt, agora);   break;
    case TELA_PERFIL:     break;
    case TELA_AJUSTES:    ajustes_atualizar(dt, agora);    break;
    case TELA_DIAGNOSTICO: diagnostico_atualizar(dt, agora); break;
    default:              home_atualizar(dt, agora);       break;
  }
  // TRAILER ON THE HIGHLIGHT: only with the home in front of everything. The
  // list is the same order as app_evento — whatever eats keys before the home
  // is also in front of it on screen.
  home_trailer_passo(tela == TELA_HOME && homePronta && login_concluido() && perfilsel_concluido() &&
                     !player_aberto() && !player_mini_ativo() && !detail_aberto() && !spainel_aberto() &&
                     !menu_aberto() && !ctx_aberto() && !vertudo_aberta() && !avisos_aberto() &&
                     !avisos_cartao_aberto() && !sintro_aberto() && !pipintro_aberto() &&
                     !novidades_aberto() && !novidades11_aberto() && !novidades12_aberto() &&
                     !novidades13_aberto() && !novidades131_aberto() && !novidades132_aberto() &&
                     !novidades133_aberto() && !novidades134_aberto() && !novidades139_aberto() && !novidades1312_aberto() && !novidades142_aberto() && !novidades148_aberto() && !telemetria_aberto() &&
                     !recintro_aberto() && !atualizacao_aberta() && !agendaviso_aberto() &&
                     !recomenda_aberta() && !recenviar_aberto() && !faixas_aberta() &&
                     !episodios_aberto() && !stream_folha_aberta() && !guia_overlay_aberta() &&
                     !registro_aberto(),
                     dt, agora);
  trailer_atualizar(agora);
  perfil_atualizar(dt, agora);
  spainel_atualizar(dt, agora);
  recomenda_atualizar(dt, agora);
  recenviar_atualizar(dt, agora);
  sintro_atualizar(dt, agora);
  novidades_atualizar(dt, agora);
  novidades11_atualizar(dt, agora);
  novidades12_atualizar(dt, agora);
  novidades13_atualizar(dt, agora);
  novidades131_atualizar(dt, agora);
  novidades132_atualizar(dt, agora);
  novidades133_atualizar(dt, agora);
  novidades134_atualizar(dt, agora);
  novidades139_atualizar(dt, agora);
  novidades1312_atualizar(dt, agora);
  novidades142_atualizar(dt, agora);
  novidades148_atualizar(dt, agora);
  telemetria_atualizar(dt, agora);
  recintro_atualizar(dt, agora);
  atualizacao_atualizar(dt, agora);
  agendaviso_atualizar(dt, agora);
  avisos_atualizar(dt, agora);
  // Program reminders: only with someone inside the app (not on login or the
  // profile choice), one check per second at most.
  if (sessao_logada() && tela != TELA_LOGIN && tela != TELA_ESCOLHA_PERFIL) {
    char lid[80], lnome[120], lbase[600];
    CatItem it;
    glem_passo(dt, agora);
    // "Watch" on the card: the channel in full screen, from wherever the person
  // is.
    if (aguardandoFonte != 2 && glem_pediu_assistir(lid, sizeof lid, lnome, sizeof lnome,
                                                     lbase, sizeof lbase) &&
        guia_item_do_canal(lid, lnome, lbase, &it)) {
      if (player_mini_ativo()) player_fechar_mini();
      tocarCanal(&it);
    }
  }
  pipintro_atualizar(dt, agora);
  if(tela==TELA_SOCIAL) social_atualizar(dt, agora);
  if(tela==TELA_ADDONS) addonsui_atualizar(dt, agora);
}

// The body of SCREEN drawing. It left app_desenhar for a function of its own
// for a single reason: the `return`s here (login, profile choice, the home's
// empty state) prevented anything from being drawn AFTER them, and the log
// panel must appear on those screens too — which are exactly where the app has
// frozen once.
// POINTER LAYERS (ponteiro.h): each sheet or modal that has the keyboard
// discards, before drawing itself, the targets of whatever is underneath — the
// pointer may only focus what the arrows would focus. The question is the same
// one app_evento's router asks ("is it open?"), only in drawing order.
#define CAMADA_SE(aberta) do { if (aberta) ponteiro_camada(); } while (0)

// EVERYTHING BEHIND THE SAVED PANEL: the screen, "See all", the poster with
// menu, the detail and the side menu. A function of its own so spainel_fundo
// can paint it directly or just once, inside the still background's FBO.
static void desenharAtrasDoPainel(void *ctx) {
  Uint32 agora = *(const Uint32 *)ctx;
  // "See all" fully covers the screen behind it (opaque background), so the
  // home does not need to be drawn underneath — the same reasoning as
  // detail_cobre_tela.
  if (!detail_cobre_tela() && !vertudo_aberta()) {
    switch (tela) {
      case TELA_EXPLORAR:   explorar_desenhar(agora);   break;
      case TELA_GUIA:       guia_desenhar(agora);       break;
      case TELA_BUSCA:      busca_desenhar(agora);      break;
      case TELA_DESCOBRIR: discover_desenhar(agora,1); break;
      case TELA_BIBLIOTECA: biblioteca_desenhar(agora); break;
      case TELA_AGENDA:     agendaui_desenhar(agora);   break;
      case TELA_PERFIL:     perfil_desenhar(agora);     break;
      case TELA_SOCIAL:     social_desenhar(agora);     break;
      case TELA_ADDONS:     addonsui_desenhar(agora);   break;
      case TELA_AJUSTES:    ajustes_desenhar(agora);    break;
      case TELA_DIAGNOSTICO: diagnostico_desenhar(agora); break;
      default:              home_desenhar(agora);       break;
    }
  }
  CAMADA_SE(vertudo_aberta());
  if (!detail_cobre_tela()) vertudo_desenhar(agora);
  // With the Saved panel on screen the poster menu is drawn AFTER it
  // (desenharTelas): it is the panel that opens it, and underneath it would be
  // under the veil.
  if (!spainel_visivel() || detail_aberto()) {
    CAMADA_SE(ctx_aberto());
    // The OK observer is global; the poster menu hint only makes sense when
    // the Home has a focused title. In Settings, Agenda and the other screens
    // OK belongs to different commands.
    if (ctx_aberto() || (tela == TELA_HOME && homePronta &&
        home_pode_opcoes_titulo() && !menu_aberto() && !detail_aberto() &&
        !vertudo_aberta() && !player_aberto() && !spainel_aberto()))
      ctx_desenhar(agora);
  }
  CAMADA_SE(detail_aberto());
  detail_desenhar(agora);
  // The top bar appears on the main screens and disappears on the detail and
  // the player, which use the whole screen. It does not shift the content on the
  // left.
  if (menu_visivel() && sidebar_permitida() && !detail_aberto()) {
    CAMADA_SE(menu_aberto());
    menu_desenhar(agora);
  }
}

static void desenharTelas(Uint32 agora) {
  static int fundoModalAjustesPronto;
  static Uint32 modalAbertoEm;
  int modalAjustes = tela == TELA_AJUSTES && ajustes_modal_aberta();
  int modalAddons = tela == TELA_ADDONS && addonsui_modal_aberta();
  if (!modalAjustes && !modalAddons) fundoModalAjustesPronto = 0;
  if (tela == TELA_LOGIN)          { login_desenhar(agora);     return; }
  if (tela == TELA_ESCOLHA_PERFIL) { perfilsel_desenhar(agora); return; }
  if (entrandoPerfil) {
    static const int dx[8] = {0, 26, 36, 26, 0, -26, -36, -26};
    static const int dy[8] = {-36, -26, 0, 26, 36, 26, 0, -26};
    GfxRect fundo = {0, 0, NV_TELA_W, NV_TELA_H};
    int ativo = (int)((agora / 95u) % 8u);
    gfx_cor(fundo, 0.0f, 0.018f, 0.018f, 0.023f, 1.0f);
    for (int i = 0; i < 8; i++) {
      float alfa = 0.18f + 0.82f * (float)((i - ativo + 8) % 8) / 7.0f;
      GfxRect ponto = {NV_TELA_W * 0.5f + dx[i] - 8,
                       NV_TELA_H * 0.5f + dy[i] - 8, 16, 16};
      gfx_cor(ponto, 0.5f, 1.0f, 1.0f, 1.0f, alfa);
    }
    return;
  }

  // THE HOME MAY BECOME READY AFTER STARTUP, and until now nobody noticed.
  //
  // homePronta came out of home_iniciar() and was never re-evaluated. On a
  // package WITH prebaked art it is born 1 and the defect does not exist — which
  // is the case of every package this project has built so far. On a package
  // WITHOUT art (the distributable, and the Tizen target's, where the .wgt is
  // read-only) it is born 0, the catalog arrives via sync seconds later,
  // home_atualizar builds the rows — and the app keeps drawing "Preparando seu
  // catalogo..." (Preparing your catalog...) forever, with 32 rows ready behind
  // it. MEASURED in the browser: "[home] 32 fileiras vindas do catalogo" in the
  // log, empty state on screen.
  if (!homePronta && home_tem_fileiras()) {
    homePronta = 1;
    printf("[app] catalogo chegou depois do arranque: home liberada\n");
    fflush(stdout);
  }

  // A real empty state, instead of a black screen that looks like a freeze.
  if (!homePronta && tela == TELA_HOME && !player_aberto() && !detail_aberto()) {
    GfxRect fundo = { 0, 0, NV_TELA_W, NV_TELA_H };
    TxtLinha t, sb;
    gfx_cor(fundo, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    t = txt_linha(TXT_TITULO2, "Preparando seu catálogo…", 255, 255, 255, 255);
    txt_desenhar(t, (NV_TELA_W - t.w) * 0.5f, 460.0f);
    sb = txt_linha(TXT_BODY,
                   sync_estado() == SYNC_RODANDO
                     ? "Buscando seus addons e o que você estava assistindo."
                     : "Se isto não sair daqui, confira seus addons na conta.",
                   160, 162, 170, 255);
    txt_desenhar(sb, (NV_TELA_W - sb.w) * 0.5f, 546.0f);
    if (menu_visivel() && sidebar_permitida()) menu_desenhar(agora);
    return;
  }

  if ((modalAjustes || modalAddons) && !player_aberto() && !detail_aberto() && !spainel_visivel()) {
    GfxRect telaInteira = { 0, 0, NV_TELA_W, NV_TELA_H };
    int podeDesfocar = gfx_snap_ok() && gfx_borrao_disponivel(2);
    float entrada;
    if (!fundoModalAjustesPronto) modalAbertoEm = agora;
    if (!fundoModalAjustesPronto || !podeDesfocar) {
      if (podeDesfocar) {
        gfx_snap_comecar();
        gfx_sem_recorte();
        glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      // The top bar enters the capture together with Settings. The modal is only
      // drawn after the blur, so it stays above both layers.
      desenharAtrasDoPainel(&agora);
      if (podeDesfocar) {
        gfx_sem_recorte();
        gfx_snap_terminar();
        gfx_borrao_gerar(2, gfx_snap_textura(), 0.0f);
        fundoModalAjustesPronto = 1;
      }
    }
    // The background gets 25% of the blur and a slight extra darkening.
    // Both follow the same ramp so the effect does not jump on opening.
    entrada = !podeDesfocar || anim_politica_reduzida ? 1.0f :
      anim_suave((float)(agora - modalAbertoEm) / 280.0f);
    if (podeDesfocar) {
      gfx_snap_desenhar();
      gfx_borrao_desenhar(2, telaInteira, 0.25f * entrada);
    }
    gfx_cor(telaInteira, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f * entrada);
    CAMADA_SE(1);
    if (modalAjustes) ajustes_modal_desenhar(agora);
    else addonsui_modal_desenhar(agora);
    return;
  }

  // The player covers everything; drawing what is behind it is wasted work
  // — the same reasoning that already applied to the stretched detail card.
  // ...except while the guide preview's video GROWS to full screen: then the
  // guide stays around the moving hole (player_desenhar).
  if (!player_aberto() || player_janela_animando(NULL, NULL, NULL, NULL)) {
    // THE STILL BACKGROUND OF THE SAVED PANEL: with the whole panel on screen,
    // everything behind it is painted ONCE into an FBO, already with the veil,
    // and the following frames draw only the copy and the panel. See
    // spainel_fundo in salvospainel.c for the C9 measurement that motivated
    // this.
    //
    // ONLY ON THE HOME and only with no other layer in between: menu, poster
    // with menu, "See all" and detail change underneath the panel or ask for
    // their own drawing. The copy is redone when the catalog changes (new rows
    // underneath) and dropped as soon as the panel starts closing.
    { int podeParar = tela == TELA_HOME && !detail_aberto() && !vertudo_aberta() &&
                      (!ctx_aberto() || ctx_do_painel()) && !menu_aberto() &&
                      !player_mini_ativo();
      spainel_fundo(podeParar, cat_revisao(), desenharAtrasDoPainel, &agora); }
    // After the menu: the two "Salvos" layers darken the whole screen and must
    // sit on top of everything the home drew, including the rail.
    CAMADA_SE(spainel_aberto());
    if (spainel_visivel() && !detail_aberto()) {
      spainel_desenhar(agora);
      CAMADA_SE(ctx_aberto());
      if (ctx_aberto() || spainel_pode_opcoes_titulo()) ctx_desenhar(agora);
    }
  }
  CAMADA_SE(player_aberto());
  player_desenhar(agora);
  // The guide overlay goes ON TOP of the player — the video keeps going behind
  // the 94% background, which is what says "the TV did not stop" while
  // switching channels.
  if (guia_overlay_aberta()) { ponteiro_camada(); guia_desenhar(agora); }
  CAMADA_SE(episodios_aberto());
  episodios_desenhar();
  CAMADA_SE(stream_folha_aberta());
  // A sheet that was just closed still has a few frames of fade. While the
  // source is opening, it must not appear over the loading art. If the person
  // opened Sources on purpose, the panel stays usable.
  if (!player_carregando() || stream_folha_aberta()) stream_folha_desenhar(agora);
  CAMADA_SE(faixas_aberta());
  if (!player_carregando() || faixas_aberta()) faixas_desenhar(agora);
}

void app_desenhar(Uint32 agora) {
  // WITH THE LOG PANEL OPEN THE UI IS NOT PAINTED.
  //
  // The panel is a nearly full-screen, opaque card (alpha 0.94): painting the
  // home underneath it would be a SECOND full-screen layer, and gfx.c has
  // already measured that two of those drop the TV's Mali-G71 to ~40fps.
  // Nothing is lost visually — there is nothing visible underneath — and what
  // shows in the 56px frame is the frame's clear color, which main.c already
  // painted.
  //
  // The animations do not stop because of this: they advance in app_atualizar,
  // which keeps running. The video also keeps playing; what it loses is the
  // alpha hole that reveals it, so the video plane stays covered while the
  // panel is up — which is the desired behavior for someone who stopped the app
  // to READ the log.
  if (!registro_aberto()) desenharTelas(agora);
  if (entrandoPerfil && !registro_aberto()) return;
  // The explainer stays ABOVE any screen (except the log panel, which is a
  // diagnostic tool): it is the first thing the person sees after this update,
  // and nothing may appear on top of it.
  player_mini_desenhar(agora);
  CAMADA_SE(sintro_aberto());
  if (!registro_aberto()) sintro_desenhar(agora);
  CAMADA_SE(novidades_aberto());
  if (!registro_aberto()) novidades_desenhar(agora);
  CAMADA_SE(novidades11_aberto());
  if (!registro_aberto()) novidades11_desenhar(agora);
  CAMADA_SE(novidades12_aberto());
  if (!registro_aberto()) novidades12_desenhar(agora);
  CAMADA_SE(novidades13_aberto());
  if (!registro_aberto()) novidades13_desenhar(agora);
  CAMADA_SE(novidades131_aberto());
  if (!registro_aberto()) novidades131_desenhar(agora);
  CAMADA_SE(novidades132_aberto());
  if (!registro_aberto()) novidades132_desenhar(agora);
  CAMADA_SE(novidades133_aberto());
  if (!registro_aberto()) novidades133_desenhar(agora);
  CAMADA_SE(novidades134_aberto());
  if (!registro_aberto()) novidades134_desenhar(agora);
  CAMADA_SE(novidades139_aberto());
  if (!registro_aberto()) novidades139_desenhar(agora);
  CAMADA_SE(novidades1312_aberto());
  if (!registro_aberto()) novidades1312_desenhar(agora);
  CAMADA_SE(novidades142_aberto());
  if (!registro_aberto()) novidades142_desenhar(agora);
  CAMADA_SE(novidades148_aberto());
  if (!registro_aberto()) novidades148_desenhar(agora);
  CAMADA_SE(telemetria_aberto());
  if (!registro_aberto()) telemetria_desenhar(agora);
  CAMADA_SE(recintro_aberto());
  if (!registro_aberto()) recintro_desenhar(agora);
  CAMADA_SE(atualizacao_aberta());
  if (!registro_aberto()) atualizacao_desenhar(agora);
  CAMADA_SE(agendaviso_aberto());
  if (!registro_aberto()) agendaviso_desenhar(agora);
  // The center only appears with the person INSIDE the app: on login and the
  // profile choice there is no one to notify, and the toast's clock only starts
  // counting on the first frame in which it can be seen (see avisos.c).
  // (perfilsel_concluido is NOT a valid guard: "Voltar: continuar como X"
  // (Back: continue as X) leaves the choice with `sair`, never with
  // `concluido`, and the center would stay mute.)
  if (!registro_aberto() && !player_aberto() && sessao_logada() &&
      tela != TELA_LOGIN && tela != TELA_ESCOLHA_PERFIL)
    avisos_desenhar(agora);
  // The reminder card sits above the player and the screen: it is a notice with
  // a time.
  CAMADA_SE(glem_cartao_aberto());
  if (!registro_aberto() && sessao_logada() && tela != TELA_LOGIN &&
      tela != TELA_ESCOLHA_PERFIL)
    glem_desenhar(agora);
  CAMADA_SE(recenviar_aberto());
  if (!registro_aberto()) recenviar_desenhar(agora);
  CAMADA_SE(recomenda_aberta());
  if (!registro_aberto()) recomenda_desenhar(agora);
  CAMADA_SE(pipintro_aberto());
  if (!registro_aberto()) pipintro_desenhar(agora);
  CAMADA_SE(diagnostico_intro_aberto());
  if (!registro_aberto()) diagnostico_intro_desenhar(agora);
  CAMADA_SE(registro_aberto());
  registro_desenhar();
}

int app_quer_sair(void) { return sair; }

void app_encerrar(void) {
  avisos_encerrar();   // clean exit: erases the live-session marker
  if (fioFonteVivo) {
    // Shutdown happens after the drawing loop: here we can wait for the transport
    // to close player/AVPlay and the other modules in a safe order. If it is
    // still RUNNING, it invalidates the response before the join; the worker
    // only writes its own slot. The wait can last ST_PRAZO_S when the network
    // does not respond, and is a teardown limitation, not a blocking join on
    // the drawing thread during the UI.
    if (atomic_load_explicit(&fonteJob.estado, memory_order_acquire) == FJOB_RUNNING) {
      novaGeracaoFonte();
      limparFontePendente();
    }
    pthread_join(fioFonte, NULL);
    fioFonteVivo = 0;
    atomic_store_explicit(&fonteJob.estado, FJOB_IDLE, memory_order_release);
  }
  aguardandoFonte = 0;
  player_encerrar();
  video_encerrar();    // releases the LS2 name before the process vanishes (deploy kills without
// warning)
  ajustes_encerrar();
  diagnostico_encerrar();
  biblioteca_encerrar();
  explorar_encerrar();
  perfil_encerrar();
  busca_encerrar();
  home_encerrar();
}
