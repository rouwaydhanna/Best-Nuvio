#include "sync.h"
#include "sessao.h"
#include "nuvem.h"
#include "perfis.h"
#include "agenda.h"
#include "lembrete.h"
#include "dados.h"
#include "addons.h"
#include "plugins.h"
#include "debrid.h"
#include "stalker.h"
#include "xtream.h"
#include "colecoes.h"
#include "contalib.h"
#include "salvos.h"
#include "mapa.h"
#include "recomenda.h"
#include "fontepref.h"
#include "buscasrec.h"
#include "trakt.h"
#include "traktauth.h"
#include "catalogo.h"
#include "vistoep.h"
#include "progresso.h"
#include "syncprog.h"
#include "ajustes.h"
#include "catordem.h"
#include "catordemcache.h"
#include "descoberta.h"
#include "homeestado.h"
#include "cachearte.h"
#include "extras.h"
#include "arteescolha.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define SY_ADD_MAX ADD_LIST_MAX

static pthread_t fio;
static int fioVivo, fioPronto;
static SyncEstado estado = SYNC_PARADO;
static char resumo[220] = "sem sincronizar";
static unsigned ultimoOk;
static unsigned ultimoErro;
static int sujoProgresso, sujoAddons, sujoAjustes;
static int falhaAddons, falhaPlugins;

// The thread does NOT touch the app: it only fills these boxes, and sync_passo applies them on the
// main loop. Without this separation, a network response would rewrite the addon list
// in the middle of a frame that was already reading from it.
static AddonRemoto addonsRem[SY_ADD_MAX];
static int nAddonsRem, temAddonsRem;
// The profiles screen can fetch the lists of ALL profiles in one read,
// but no URL (which may contain a key) enters the active list before the PIN and
// the choice. Each group stays private until sync_passo applies the chosen one.
static struct {
  int perfil, n;
  AddonRemoto lista[SY_ADD_MAX];
} addonsAntes[CONTA_PERFIL_MAX];
static int nAddonsAntes, addonsAntesProntos;
static char donoAddonsAntes[80];
// A list larger than the limit can be used partially on this TV, but
// cannot go back to the account by push: that would erase the items that were left out.
static int addonsRemCortados;
// Addons ready BEFORE the end of the cycle. See the early publishing in
// sync_passo. `volatile` because the writer is the sync thread and the reader is the
// main thread, and the barrier here is the same as `fioPronto` has always been: the value is only
// set AFTER the buffer is full.
static volatile int addonsCedo;
static PluginRepo pluginsRem[PLUGIN_REPO_MAX];
static int nPluginsRem, temPluginsRem;
static volatile int pluginsCedo;
static int cachePerfil = -1;
static char cacheDono[80];

// The account is the source of truth, but a temporary failure in it must not
// leave the TV without the sources that already worked in the previous session. The file
// stays in the private data directory and is separated by account and profile.
static void nomeCache(char *dst, size_t tam, const char *classe,
                      const char *dono, int perfil) {
  char seguro[73];
  size_t i;
  snprintf(seguro, sizeof seguro, "%.72s", dono ? dono : "");
  for (i = 0; seguro[i]; i++)
    if (!((seguro[i] >= 'a' && seguro[i] <= 'z') ||
          (seguro[i] >= 'A' && seguro[i] <= 'Z') ||
          (seguro[i] >= '0' && seguro[i] <= '9') || seguro[i] == '-'))
      seguro[i] = '_';
  snprintf(dst, tam, "%s-%s-p%d.json", classe, seguro, perfil);
}

static void guardarAddonsCache(const char *dono, int perfil) {
  char arquivo[150];
  Jsw w;
  int i;
  if (!dono || !*dono || perfil < 1 || nAddonsRem < 1) return;
  nomeCache(arquivo, sizeof arquivo, "addons-cache", dono, perfil);
  jsw_iniciar(&w); jsw_arr_ini(&w);
  for (i = 0; i < nAddonsRem; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", addonsRem[i].url);
    jsw_cs(&w, "name", addonsRem[i].nome);
    jsw_cb(&w, "enabled", addonsRem[i].ativo);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w);
  if (jsw_texto_final(&w)) dados_gravar(arquivo, jsw_texto_final(&w));
  jsw_livre(&w);
}

static void guardarPluginsCache(const char *dono, int perfil) {
  char arquivo[150];
  Jsw w;
  int i;
  if (!dono || !*dono || perfil < 1 || nPluginsRem < 1) return;
  nomeCache(arquivo, sizeof arquivo, "plugins-cache", dono, perfil);
  jsw_iniciar(&w); jsw_arr_ini(&w);
  for (i = 0; i < nPluginsRem; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", pluginsRem[i].url);
    jsw_cs(&w, "name", pluginsRem[i].nome);
    jsw_cs(&w, "repo_type", pluginsRem[i].tipo);
    jsw_cb(&w, "enabled", pluginsRem[i].ativo);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w);
  if (jsw_texto_final(&w)) dados_gravar(arquivo, jsw_texto_final(&w));
  jsw_livre(&w);
}

static void restaurarFontesCache(void) {
  char arquivo[150], *r, dono[80];
  int perfil, fonte, k;
  const char *p;
  if (!sessao_logada() || perfis_precisa_escolher() || !perfis_dono()[0]) return;
  perfil = perfis_ativo();
  snprintf(dono, sizeof dono, "%s", perfis_dono());
  if (cachePerfil == perfil && !strcmp(cacheDono, dono)) return;
  // No list from the previous profile may serve as a source while the account
  // fetches the new profile's list.
  if (addons_perfil_da_lista() > 0 && addons_perfil_da_lista() != perfil)
    addons_esquecer();
  plugins_definir_lista(NULL, 0);
  plugins_local_perfil(dono, perfis_ativo_plugins());

  fonte = perfis_ativo_addons();
  nomeCache(arquivo, sizeof arquivo, "addons-cache", dono, fonte);
  r = dados_ler(arquivo);
  if (r) {
    AddonRemoto lista[SY_ADD_MAX];
    k = 0;
    for (p = js_raiz_array(r); p && k < SY_ADD_MAX; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      char b[16];
      memset(&lista[k], 0, sizeof lista[k]);
      if (!js_texto(p, f, "url", lista[k].url, sizeof lista[k].url) ||
          strncmp(lista[k].url, "https://", 8)) continue;
      // Earlier caches had url[600] and could store a configuration
      // cut exactly at byte 599. The account pull repopulates this entry.
      if (strlen(lista[k].url) == 599 ||
          strlen(lista[k].url) == sizeof lista[k].url - 1) continue;
      js_texto(p, f, "name", lista[k].nome, sizeof lista[k].nome);
      lista[k].ativo = js_bruto(p, f, "enabled", b, sizeof b)
                       ? strcmp(b, "false") != 0 : 1;
      k++;
    }
    if (k) {
      int mudou = addons_definir_lista(lista, k);
      addons_marcar_da_conta(perfil);
      if (mudou) desc_repetir_addons();
      printf("[sync] %d addons restaurados do cache do perfil %d\n", k, perfil);
    }
    free(r);
  }

  nomeCache(arquivo, sizeof arquivo, "plugins-cache", dono,
            perfis_ativo_plugins());
  r = dados_ler(arquivo);
  if (r) {
    PluginRepo lista[PLUGIN_REPO_MAX];
    k = 0;
    for (p = js_raiz_array(r); p && k < PLUGIN_REPO_MAX; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      char b[16];
      memset(&lista[k], 0, sizeof lista[k]);
      if (!js_texto(p, f, "url", lista[k].url, sizeof lista[k].url) ||
          strncmp(lista[k].url, "https://", 8)) continue;
      js_texto(p, f, "name", lista[k].nome, sizeof lista[k].nome);
      js_texto(p, f, "repo_type", lista[k].tipo, sizeof lista[k].tipo);
      lista[k].ativo = js_bruto(p, f, "enabled", b, sizeof b)
                       ? strcmp(b, "false") != 0 : 1;
      k++;
    }
    if (k) {
      plugins_definir_lista(lista, k);
      printf("[sync] %d repositorios restaurados do cache do perfil %d\n", k, perfil);
    }
    free(r);
  }
  cachePerfil = perfil;
  snprintf(cacheDono, sizeof cacheDono, "%s", dono);
}

static char traktTok[300];
static int  temTraktRem;

// Service keys that the account stores and the app used to read from the owner's file.
// MEASURED on the real account: the providers present are animeskip, debrid:*,
// introdb, mdblist and tmdb — and there is NO "trakt". The trakt reader stays here
// because the RPC is the same and the row shows up as soon as the web app writes it.
static char tmdbKey[120], mdbKey[120];
static int  temTmdb, temMdb;


// Counts from the last cycle, so the settings screen summary can tell
// the truth instead of an unqualified "synced". Watched and library stopped being ONLY a count
// — see the big note in the "read-only" section.
static int cVistos, cBiblio, cColecoes, temAjustesPerfil, temCatHome;

// The profile's settings blob, raw, waiting to be applied on the main thread — and,
// since the settings push (#85), KEPT after that: it is the BASE of the stitch
// that goes up. See ajustes_mesclar_blob.
// `aplicarAjustes` starts on: at startup there is no local change to
// preserve, and that is when the account has to dictate.
//
// ALLOCATED, and not a fixed vector. MEASURED on the TV with a real account: the blob
// did not fit in 4096 bytes and the app refused to apply it — the refusal was right
// (applying half the options would bring half the account and half the default), but the
// effect was that the feature simply did not work. The web app stores in the same
// object many more keys than this app knows, and picking a ceiling here is
// picking an account that will not work.
static char *ajustesBlob;
static int  temAjustesBlob;
static int  aplicarAjustes = 1;
// On-disk flag: the person already changed settings on this TV after the last
// sync_reaplicar_ajustes. Without it, EVERY startup began with aplicarAjustes=1
// and the account blob (still without the local changes — the TV does not push layout)
// overwrote ajustes.txt. See sync_proteger_ajustes_locais.
#define SY_AJUSTES_LOCAIS "ajustes-locais.txt"

static void carregarProtecaoAjustes(void) {
  static int ja = 0;
  char *t;
  if (ja) return;
  ja = 1;
  t = dados_ler(SY_AJUSTES_LOCAIS);
  if (t && t[0] == '1') {
    aplicarAjustes = 0;
    printf("[sync] ajustes locais protegidos: blob da conta nao reaplica neste arranque\n");
    fflush(stdout);
  }
  free(t);
}

// The home rows' order, raw, also waiting for the main thread. It is not
// counted like the other read-only ones: it is the person's home, and until now the
// response arrived, became a number in the summary and was thrown away.
static char *catHomeBlob;
static int   temCatHomeBlob;
// The order cache is per profile. When the person switches profile, the
// previous order has to leave before the new one enters; when the app updates, it
// enters before the first network response.
static int catordemCachePerfil = -1;
// Which profile the in-flight cycle belongs to, and what it left pending. See
// sync_iniciar (request with the thread alive) and sync_passo (repeat on finishing).
static int perfilDoCiclo, cicloInterrompido, pedidoComFioVivo;
static char *colBlob;       // sync_pull_collections, lido por colecoes.c no fio principal
static int   temColBlob;
// sync_pull_library and sync_pull_watched_items, raw, read by contalib.c on the
// main thread. Keeping the body instead of counting is this issue's fix: the
// two responses were freed after being counted.
static char *bibBlob;
static int   temBibBlob;
static char *vistosBlob;
static int   temVistosBlob;

// ---------------------------------------------------------------- utilitarios

static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }

// ---------------------------------------------------------------- addons

static void prebuscarAddons(void) {
  char consulta[400], dono[80];
  char donoOriginal[80];
  char *r;
  const char *p;
  int st = 0;
  if (!perfis_dono()[0]) return;
  snprintf(donoOriginal, sizeof donoOriginal, "%s", perfis_dono());
  nuvem_url_escapar(perfis_dono(), dono, sizeof dono);
  snprintf(consulta, sizeof consulta,
           "user_id=eq.%s&select=*&order=profile_id.asc,sort_order.asc", dono);
  r = sessao_tabela("addons", consulta, &st);
  if (!ok2xx(r, st)) { free(r); return; }
  if (!sessao_logada() || strcmp(donoOriginal, perfis_dono())) {
    free(r);
    return;
  }
  nAddonsAntes = 0;
  for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    int perfil = (int)js_num(p, f, "profile_id", 0), q, k;
    char b[16];
    if (perfil <= 0) continue;
    for (q = 0; q < nAddonsAntes && addonsAntes[q].perfil != perfil; q++);
    if (q == nAddonsAntes) {
      if (nAddonsAntes == CONTA_PERFIL_MAX) continue;
      addonsAntes[q].perfil = perfil;
      addonsAntes[q].n = 0;
      nAddonsAntes++;
    }
    k = addonsAntes[q].n;
    if (k == SY_ADD_MAX) continue;
    memset(&addonsAntes[q].lista[k], 0, sizeof addonsAntes[q].lista[k]);
    if (!js_texto(p, f, "url", addonsAntes[q].lista[k].url,
                  sizeof addonsAntes[q].lista[k].url)) continue;
    if (strlen(addonsAntes[q].lista[k].url) == sizeof addonsAntes[q].lista[k].url - 1)
      continue;
    js_texto(p, f, "name", addonsAntes[q].lista[k].nome,
             sizeof addonsAntes[q].lista[k].nome);
    addonsAntes[q].lista[k].ativo = js_bruto(p, f, "enabled", b, sizeof b)
                                    ? strcmp(b, "false") != 0 : 1;
    addonsAntes[q].n++;
  }
  free(r);
  snprintf(donoAddonsAntes, sizeof donoAddonsAntes, "%s", donoOriginal);
  addonsAntesProntos = 1;
  printf("[sync] %d lista(s) de addons preparadas na escolha de perfil\n", nAddonsAntes);
}

static void puxarAddons(void) {
  char consulta[400], dono[80], donoOriginal[80];
  char *r;
  int st = 0, k = 0, perfilFonte;
  const char *p;

  if (!perfis_dono()[0]) return;
  addonsRemCortados = 0;
  snprintf(donoOriginal, sizeof donoOriginal, "%s", perfis_dono());
  perfilFonte = perfis_ativo_addons();
  nuvem_url_escapar(perfis_dono(), dono, sizeof dono);
  // MEASURED: `sync_pull_addons` DOES NOT EXIST on this server (PGRST202), and the
  // `tv_addons` table does not either (PGRST205). The only path that answers is the
  // `addons` table, which is exactly the web app's happy path.
  // perfis_ativo_addons(), not perfis_ativo(): a profile marked
  // uses_primary_plugins READS profile 1's addons. Asking by its own index
  // the response came back empty and the profile opened with no addons at all.
  snprintf(consulta, sizeof consulta,
           "user_id=eq.%s&profile_id=eq.%d&select=*&order=sort_order.asc",
           dono, perfilFonte);
  // With the anonymous key RLS answers 401 "permission denied for table
  // addons": reading someone's rows requires the token of whoever is asking.
  r = sessao_tabela("addons", consulta, &st);
  if (!ok2xx(r, st)) {
    falhaAddons = 1;
    if (r && nuvem_erro_ausente(r)) printf("[sync] tabela addons ausente\n");
    else if (st) printf("[sync] leitura de addons: HTTP %d\n", st);
    free(r);
    return;
  }
  for (p = js_raiz_array(r); p && k < SY_ADD_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char b[16];
    memset(&addonsRem[k], 0, sizeof addonsRem[k]);
    if (!js_texto(p, f, "url", addonsRem[k].url, sizeof addonsRem[k].url)) continue;
    if (strlen(addonsRem[k].url) == sizeof addonsRem[k].url - 1) {
      addonsRemCortados = 1;
      continue;
    }
    js_texto(p, f, "name", addonsRem[k].nome, sizeof addonsRem[k].nome);
    // Absent counts as ON: that is how the web reads it, and an addon that disappears
    // because of a field the server did not send is worse than one extra.
    addonsRem[k].ativo = js_bruto(p, f, "enabled", b, sizeof b)
                         ? (strcmp(b, "false") != 0) : 1;
    k++;
  }
  addonsRemCortados |= p != NULL;
  if (addonsRemCortados)
    printf("[sync] addons: lista parcial (limite de quantidade ou URL), envio bloqueado\n");
  free(r);
  nAddonsRem = k;
  temAddonsRem = 1;
  if (k && !addonsRemCortados && perfilDoCiclo == perfis_ativo() &&
      !strcmp(donoOriginal, perfis_dono()))
    guardarAddonsCache(donoOriginal, perfilFonte);
  // RECORDS THE REQUESTED PROFILE, and not just the result. The defect that led to this
  // line (secondary profile with "0 addons", report from Mane155) was a
  // WELL-FORMED request for the wrong profile: PostgREST answers 200 with an empty array,
  // with no error at all, and the log had not a single clue about which profile_id
  // had been queried. `perfil != ativo` with `0 linha(s)` is the exact
  // signature of this class of error.
  printf("[sync] addons: perfil %d (ativo %d) -> %d linha(s)\n",
         perfilFonte, perfis_ativo(), k);
}

static void puxarPlugins(void) {
  char consulta[400], dono[80], donoOriginal[80];
  char *r;
  int st=0,k=0,perfilFonte;
  const char *p;
  if (!perfis_dono()[0]) return;
  snprintf(donoOriginal,sizeof donoOriginal,"%s",perfis_dono());
  perfilFonte=perfis_ativo_plugins();
  nuvem_url_escapar(perfis_dono(),dono,sizeof dono);
  snprintf(consulta,sizeof consulta,
    "user_id=eq.%s&profile_id=eq.%d&select=*&order=sort_order.asc",
    dono,perfilFonte);
  r=sessao_tabela("plugins",consulta,&st);
  if(!ok2xx(r,st)) {
    falhaPlugins=1;
    if(st) printf("[sync] leitura de plugins: HTTP %d\n",st);
    free(r); return;
  }
  for(p=js_raiz_array(r);p && k<PLUGIN_REPO_MAX;p=js_prox(js_fim(p))) {
    const char *f=js_fim(p); char b[16];
    memset(&pluginsRem[k],0,sizeof pluginsRem[k]);
    if(!js_texto(p,f,"url",pluginsRem[k].url,sizeof pluginsRem[k].url)) continue;
    js_texto(p,f,"name",pluginsRem[k].nome,sizeof pluginsRem[k].nome);
    js_texto(p,f,"repo_type",pluginsRem[k].tipo,sizeof pluginsRem[k].tipo);
    pluginsRem[k].ativo=js_bruto(p,f,"enabled",b,sizeof b)?strcmp(b,"false")!=0:1;
    k++;
  }
  free(r);
  nPluginsRem=k; temPluginsRem=1;
  if(k && perfilDoCiclo==perfis_ativo() &&
     !strcmp(donoOriginal,perfis_dono()))
    guardarPluginsCache(donoOriginal,perfilFonte);
  printf("[sync] plugins: perfil %d (ativo %d) -> %d repositorio(s)\n",
         perfilFonte,perfis_ativo(),k);
}

static void empurrarAddons(void) {
  AddonRemoto atuais[SY_ADD_MAX];
  Jsw w;
  char *r;
  int st = 0, n, i;

  if (addonsRemCortados) {
    printf("[sync] envio de addons bloqueado: a lista da conta ultrapassa %d\n",
           SY_ADD_MAX);
    return;
  }
  n = addons_exportar(atuais, SY_ADD_MAX);
  // An empty local list does NOT become a push. An empty push erases the person's addons on
  // all their devices, and "I have not loaded anything yet" is indistinguishable from
  // "the user removed everything" from this side.
  if (n <= 0) return;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  // The SAME profile as the read. Reading from profile 1 and writing to the current profile's
  // index would create a diverging copy on every sync; writing to 1 without reading from it
  // would overwrite the addons of whoever shares.
  jsw_ci(&w, "p_profile_id", perfis_ativo_addons());
  jsw_chave(&w, "p_addons");
  jsw_arr_ini(&w);
  for (i = 0; i < n; i++) {
    jsw_obj_ini(&w);
    jsw_cs(&w, "url", atuais[i].url);
    jsw_ci(&w, "sort_order", i);
    jsw_cb(&w, "enabled", atuais[i].ativo);
    if (atuais[i].nome[0]) jsw_cs(&w, "name", atuais[i].nome);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_push_addons", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  if (!ok2xx(r, st)) printf("[sync] push de addons falhou (HTTP %d)\n", st);
  else sujoAddons = 0;
  free(r);
}

// ---------------------------------------------------------------- credenciais

static void puxarCredenciais(void) {
  Jsw w;
  char *r;
  int st = 0;
  const char *p;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_pull_provider_credentials", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  if (!ok2xx(r, st)) { free(r); return; }

  // Trakt, debrid and mdblist share the SAME RPC, separated only by the
  // `provider` field. One read serves all three.
  for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char prov[48], cred[900];
    if (!js_texto(p, f, "provider", prov, sizeof prov)) continue;
    if (!js_bruto(p, f, "credential_json", cred, sizeof cred)) continue;
    if (!strcmp(prov, "trakt")) {
      // The credential_json may come as an OBJECT or as a JSON string — the web
      // handles both. Here it is enough to look for the key inside the raw text.
      char tk[300];
      if (js_texto(cred, cred + strlen(cred), "access_token", tk, sizeof tk)) {
        snprintf(traktTok, sizeof traktTok, "%s", tk);
        temTraktRem = 1;
      }
    }
    else if (!strcmp(prov, "tmdb")) {
      if (js_texto(cred, cred + strlen(cred), "api_key", tmdbKey, sizeof tmdbKey))
        temTmdb = 1;
    }
    else if (!strcmp(prov, "mdblist")) {
      if (js_texto(cred, cred + strlen(cred), "api_key", mdbKey, sizeof mdbKey))
        temMdb = 1;
    }
    else if (!strncmp(prov, "debrid:", 7)) {
      // The loose key serves to resolve a torrent without url (debrid.c). Whoever has
      // the key embedded in the addon URL is not affected: those already come with a url.
      char k[200];
      if (js_texto(cred, cred + strlen(cred), "api_key", k, sizeof k))
        debrid_definir_chave(prov + 7, k);
    }
  }
  free(r);
}

// ---------------------------------------------------------------- progress
//
// Lives in syncprog.c (pull/push/apply) on top of progresso.c (the local record).
// It left here for two reasons: to have a test without bringing up the whole cycle, and
// because the format this file sent diverged from the web in three points
// (key, series type, time) — PLANO-PROGRESSO.md, Part 1.

// ---------------------------------------------------------------- so leitura

// THESE SURFACES WERE COUNTED AND THROWN AWAY, and that was the reported defect.
//
// What was written here before — "the native app has no screen of its own for
// them" — was true for SAVED and for WATCHED when this file
// was born, and stopped being so: the Library screen exists (src/biblioteca.c) and the
// "watched" history exists (cat_historico_definir_id). The code did not
// keep up. The effect measured by the reporter (@Haylefal, webOS 4) was an empty
// Library with the "LOCAL" badge on an account that had items: the response
// arrived, became a number in the settings summary and the body was freed.
//
// The other side of the rule still holds: the app PULLS and does not PUSH any
// of these. Pushing a list this app does not edit would send an empty list,
// and an empty list erases the data on the person's other devices (section 1.6, rule 2).
//
// An RPC the server does not have is NOT asked again — one trip per cycle,
// forever, against an error that never changes.
#define SY_AUSENTES 8
static const char *ausentes[SY_AUSENTES];
static int nAusentes;

static int jaAusente(const char *funcao) {
  int i;
  for (i = 0; i < nAusentes; i++)
    if (!strcmp(ausentes[i], funcao)) return 1;
  return 0;
}

// Pulls an array RPC, COUNTS the rows and KEEPS the body in *destino, for the
// main thread to interpret. Returns the count, or -1 when there was no useful
// response (and then *destino stays as it was).
//
// It replaced a `contarRpc` that only returned the number. The collections already showed
// why it was no good: to keep the body, they called the SAME RPC
// TWICE per cycle — once to count, once to store. The cycle had
// eight requests and one of them was an exact copy of the previous one.
//
// The body is NOT interpreted here. This is the network thread; touching the catalog, the
// collections or the rows from here is touching a vector that the draw code is reading
// at the same instant — the same reason the addons wait for sync_passo.
static int puxarBlob(const char *funcao, const char *corpo, char **destino) {
  char *r;
  int st = 0, k = 0;
  const char *p;
  if (jaAusente(funcao)) return -1;
  r = sessao_rpc(funcao, corpo, &st);
  if (!ok2xx(r, st)) {
    if (r && nuvem_erro_ausente(r)) {
      printf("[sync] %s nao existe neste servidor\n", funcao);
      if (nAusentes < SY_AUSENTES) ausentes[nAusentes++] = funcao;
    } else if (st) {
      printf("[sync] %s: HTTP %d\n", funcao, st);
    }
    free(r);
    return -1;
  }
  for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) k++;
  if (destino) { free(*destino); *destino = r; }
  else free(r);
  return k;
}

// Appends the JSON array `pagina` to the end of the array `*acum` (both `[...]`, as
// every Supabase RPC answers). Returns 1 if it appended. Does not validate the JSON: the one that
// reads is contalib, with js.c, which already tolerates whatever comes.
static int colarArray(char **acum, const char *pagina) {
  const char *a, *b, *fa;
  size_t na, nb;
  char *novo;
  if (!*acum) return 0;
  a = strchr(pagina, '[');
  b = strrchr(pagina, ']');
  if (!a || !b || b <= a) return 0;
  a++;
  while (a < b && (unsigned char)*a <= ' ') a++;
  if (a >= b) return 1;                      // pagina vazia: nada a colar
  fa = strrchr(*acum, ']');
  if (!fa) return 0;
  na = (size_t)(fa - *acum);
  nb = (size_t)(b - a);
  novo = (char *)malloc(na + nb + 3);
  if (!novo) return 0;
  memcpy(novo, *acum, na);
  // An empty accumulated array ("[]") gets no comma before the first item.
  { size_t z = na;
    while (z > 0 && (unsigned char)novo[z - 1] <= ' ') z--;
    na = z;
    if (na > 0 && novo[na - 1] != '[') novo[na++] = ','; }
  memcpy(novo + na, a, nb);
  novo[na + nb] = ']';
  novo[na + nb + 1] = 0;
  free(*acum);
  *acum = novo;
  return 1;
}

// The whole `sync_pull_library`, in CONTALIB_PAGINA pages, until one comes
// incomplete or CONTALIB_PAGINAS pages. Returns the total rows (-1 when
// the FIRST page failed — the following ones failing only shorten the list, and
// a short list is still better than none: contalib keeps the most recent of
// what arrived).
static int puxarBiblioteca(int perfil, char **destino) {
  char corpo[160];
  char *acum = NULL, *pag = NULL;
  int pagina, total = 0, c;
  for (pagina = 0; pagina < CONTALIB_PAGINAS; pagina++) {
    snprintf(corpo, sizeof corpo,
             "{\"p_profile_id\":%d,\"p_limit\":%d,\"p_offset\":%d}",
             perfil, CONTALIB_PAGINA, pagina * CONTALIB_PAGINA);
    c = puxarBlob("sync_pull_library", corpo, pagina ? &pag : &acum);
    if (c < 0) {
      if (!pagina) return -1;
      printf("[sync] biblioteca: pagina %d falhou; ficando com %d linhas\n",
             pagina + 1, total);
      break;
    }
    if (pagina && pag) {
      if (!colarArray(&acum, pag)) {
        printf("[sync] biblioteca: pagina %d nao colou; ficando com %d linhas\n",
               pagina + 1, total);
        free(pag); pag = NULL;
        break;
      }
      free(pag); pag = NULL;
    }
    total += c;
    if (c < CONTALIB_PAGINA) break;
    if (pagina + 1 == CONTALIB_PAGINAS)
      printf("[sync] biblioteca: %d linhas baixadas e a conta tem mais; o "
             "resto nao foi pedido\n", total);
  }
  free(pag);
  if (destino) { free(*destino); *destino = acum; }
  else free(acum);
  return total;
}

// The settings blob is NOT counted, it is read: it is the person's layout. Until now
// this RPC only fed a number in the summary, and the ~40 preferences came from
// the defaults transcribed by hand from the profile of whoever built the package.
static int puxarAjustesPerfil(const char *corpo) {
  char *r;
  int st = 0, ok = 0;
  const char *p;
  carregarProtecaoAjustes();
  // ALWAYS PULLS, even with local protection on — and that is this version's
  // change. The blob is the BASE of the upward stitch: without it, empurrarAjustes has
  // nothing to rewrite and would stay silent forever, precisely on the TV that
  // just protected the local settings. What the protection decides now is only whether
  // the blob is APPLIED (temAjustesBlob below), not whether it is fetched.
  r = sessao_rpc("sync_pull_profile_settings_blob", corpo, &st);
  if (!ok2xx(r, st)) { free(r); return 0; }
  // The response is [{ "settings_json": { ... } }]; what matters is the object
  // inside, raw and WHOLE.
  p = js_raiz_array(r);
  if (p) {
    const char *fimObj = js_fim(p);
    const char *k = strstr(p, "\"settings_json\"");
    if (k && k < fimObj) {
      const char *v = strchr(k, ':');
      if (v) {
        v++;
        while (*v && (unsigned char)*v <= ' ') v++;
        if (*v == '{') {
          const char *f = js_fim(v);
          size_t n = (size_t)(f - v);
          char *novo = (char *)malloc(n + 1);
          if (novo) {
            memcpy(novo, v, n);
            novo[n] = 0;
            free(ajustesBlob);
            ajustesBlob = novo;
            temAjustesBlob = aplicarAjustes;
            ok = 1;
            printf("[sync] blob de ajustes: %d bytes\n", (int)n);
          }
        } else {
          // The web also accepts the blob as a serialized JSON STRING. This
          // server returns an object; if one day it returns a string, the right thing is to
          // say so, not to apply a piece.
          printf("[sync] blob de ajustes nao veio como objeto; nao aplicado\n");
        }
      }
    }
  }
  free(r);
  return ok;
}

// SETTINGS FROM THIS TV -> ACCOUNT (#85). Pushes the STITCHED blob: what came from the
// account, with the local values written over the keys this app
// knows. See ajustes_mesclar_blob for the rule on what goes up.
//
// THREE LOCKS, all against the same family of defect — the device erasing data from the
// account:
//   1. NO BASE, NO PUSH. If no pull for this profile brought a blob (network down,
//      first startup, profile with no saved settings), there is nothing to stitch and
//      nothing is sent. Building a blob from scratch here would send this app's ~40 keys
//      and erase all the others from the account — the "empty list erases
//      everything" of section 1.6, in its settings version.
//   2. AFTER THIS SAME CYCLE'S PULL. The base is always the newest the
//      server gave, so what only the web changed is not overwritten by an old blob
//      kept in memory.
//   3. ONLY A KEY THAT ALREADY EXISTS, only its value (ajustes_mesclar_blob).
//
// The stored base is swapped for what was ACCEPTED: without that, the next cycle
// would stitch over a blob the server no longer has and would send the same
// difference again.
static void empurrarAjustes(void) {
  char *mesclado = NULL, *r;
  Jsw w;
  int st = 0;
  if (!sujoAjustes) return;
  if (jaAusente("sync_push_profile_settings_blob")) return;
  if (!ajustesBlob) {
    printf("[sync] ajustes locais pendentes, mas sem blob da conta para costurar: nada enviado\n");
    return;
  }
  if (ajustes_mesclar_blob(ajustesBlob, &mesclado) <= 0 || !mesclado) {
    // Nothing different from what the account already has: pending resolved without a trip.
    free(mesclado);
    sujoAjustes = 0;
    return;
  }
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_cs(&w, "p_platform", "tv");
  jsw_chave(&w, "p_settings_json");
  jsw_bruto(&w, mesclado);
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_push_profile_settings_blob", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  if (ok2xx(r, st)) {
    sujoAjustes = 0;
    free(ajustesBlob);
    ajustesBlob = mesclado;
    // Does NOT set temAjustesBlob: the blob now IS the local state: applying it
    // would be work to change nothing.
    printf("[sync] ajustes desta TV guardados na conta\n");
  } else {
    free(mesclado);
    if (r && nuvem_erro_ausente(r)) {
      // THE SERVER DOES NOT HAVE THE FUNCTION. It is the case that keeps `ajustes-locais.txt`
      // existing: without push, the only defense against the next startup undoing
      // the local change remains not applying the blob.
      printf("[sync] sync_push_profile_settings_blob nao existe neste servidor: "
             "ajustes ficam locais (ajustes-locais.txt)\n");
      if (nAusentes < SY_AUSENTES)
        ausentes[nAusentes++] = "sync_push_profile_settings_blob";
    } else {
      // `sujoAjustes` STAYS ON: 5xx and network down are to be retried on the
      // next cycle. A 4xx stays too — it is cheap, and the cycle is 5 minutes.
      printf("[sync] push de ajustes falhou (HTTP %d)\n", st);
    }
  }
  free(r);
}

// The whole response is stored, not interpreted here: the one that reads is catordem.c,
// on the main thread. Interpreting on this thread is changing the order of the rows in the middle of
// a frame that is already drawing the home — the same reason that makes the addons
// wait for sync_passo.
static int puxarCatHome(const char *corpo) {
  char *r;
  int st = 0;
  if (jaAusente("sync_pull_home_catalog_settings")) return 0;
  r = sessao_rpc("sync_pull_home_catalog_settings", corpo, &st);
  if (!ok2xx(r, st)) {
    // PRINTS, as the contarRpc that used to be here already did. Without this line
    // the missing RPC and the empty response have the SAME symptom in the log —
    // silence — and that is exactly what happened on the first deploy: there was no way
    // to tell whether the server lacks the function or the account configured no
    // order at all. One case is a server limitation, the other is the app
    // working; confusing them costs an investigation session.
    printf("[sync] ordem de catalogos: HTTP %d%s\n", st,
           (r && nuvem_erro_ausente(r)) ? " (funcao nao existe neste servidor)" : "");
    if (r && nuvem_erro_ausente(r) && nAusentes < SY_AUSENTES)
      ausentes[nAusentes++] = "sync_pull_home_catalog_settings";
    free(r);
    return 0;
  }
  free(catHomeBlob);
  catHomeBlob = r;          // the main thread frees it after reading
  temCatHomeBlob = 1;
  return 1;
}

static void puxarSoLeitura(void) {
  char corpo[160];
  int perfil = perfis_ativo();

  snprintf(corpo, sizeof corpo, "{\"p_profile_id\":%d}", perfil);
  cColecoes = puxarBlob("sync_pull_collections", corpo, &colBlob);
  if (cColecoes > 0) temColBlob = 1;
  if (nuvem_freio_ativo()) return;

  // THE LIBRARY IS PAGINATED, and the old code did not send the page.
  //
  // READ in the web app (NuvioWeb-0.3.38-beta,
  // js/core/profile/savedLibrarySyncService.js:7): the service it calls
  // "saved library" uses the RPC `sync_pull_library` with
  // { p_profile_id, p_limit, p_offset } and sums pages of 500 until one comes
  // incomplete.
  //
  // THE DEAD CALL THAT LEFT HERE: there was a second request to
  // `sync_pull_saved_library`, with these same parameters. That function does not
  // exist — not on this server (PGRST202, measured and recorded in section 1.4 of
  // PLANO-CONTA-SYNC.md, line 114) nor anywhere else: the web itself,
  // in the file above, calls `sync_pull_library`. The table in section 1.4 lists
  // "Library" and "Saved library" as two surfaces; they are the SAME, and the
  // old code had the two halves swapped — it called `sync_pull_library`
  // without the page parameters and `sync_pull_saved_library` with them.
  //
  // PAGES UNTIL ONE COMES INCOMPLETE, like the web. It was ONE page of the ceiling's size
  // (200), and that hid the newly saved title for whoever has more than that:
  // the server does not promise an order, so the first page is not the newest
  // ones (issue from Owlphibia29, "the counter never went past 205"). The pages
  // are GLUED into a single array and contalib keeps the most recent CONTALIB_MAX.
  cBiblio = puxarBiblioteca(perfil, &bibBlob);
  if (cBiblio >= 0) temBibBlob = 1;
  if (nuvem_freio_ativo()) return;

  // MEASURED: `p_page` starts at 1. With 0 the server answers 400 "OFFSET must
  // not be negative" — its calculation is (p_page - 1) * p_page_size.
  // 900 is the web's page size (WATCHED_ITEMS_PAGE_SIZE), not a number
  // picked here.
  snprintf(corpo, sizeof corpo,
           "{\"p_profile_id\":%d,\"p_page\":1,\"p_page_size\":900}", perfil);
  cVistos = puxarBlob("sync_pull_watched_items", corpo, &vistosBlob);
  if (cVistos >= 0) temVistosBlob = 1;
  if (nuvem_freio_ativo()) return;

  snprintf(corpo, sizeof corpo,
           "{\"p_profile_id\":%d,\"p_platform\":\"tv\"}", perfil);
  temAjustesPerfil = puxarAjustesPerfil(corpo);
  if (nuvem_freio_ativo()) return;

  snprintf(corpo, sizeof corpo,
           "{\"p_profile_id\":%d,\"p_platform\":\"home_catalog_shared\"}", perfil);
  temCatHome = puxarCatHome(corpo);
}

// ---------------------------------------------------------------- ciclo

static void *rodar(void *u) {
  (void)u;
  falhaAddons = falhaPlugins = 0;
  perfis_puxar();
  if (nuvem_freio_ativo()) {
    snprintf(resumo, sizeof resumo, "sem conexão com a conta; tentando novamente");
    estado = SYNC_FALHOU;
    fioPronto = 1;
    return NULL;
  }
  if (perfis_precisa_escolher()) prebuscarAddons();
  // PENDING PROFILE CHOICE: STOP HERE, and do not guess profile 1.
  //
  // Issue #19, "Random Profile Data Appears Briefly Before My Trakt Profile
  // Loads". Everything else in this cycle is PER PROFILE — addons, credentials,
  // progress, library, watched, collections, settings, home catalogs; each
  // RPC carries p_profile_id. `ativo` is born as 1 (perfis.c) and only becomes the real
  // profile when someone chooses. On an account with more than one profile and no
  // saved choice ON THIS TV, the first cycle pulled everything from profile 1, the home
  // was built with its data, the person chose their profile and everything switched —
  // which is exactly what the reporter describes and filmed.
  //
  // This WAS KNOWN and was written in app.c, at the point that runs the second
  // cycle: "brings THIS profile's addons and progress, and not profile 1's that the
  // first cycle picked up for lack of a choice". The second round fixed the
  // data; it did not fix what the person had already seen on screen.
  //
  // An empty home for a few seconds is better than another profile's home. And it
  // costs nothing for whoever already chose: with a saved profile, perfis_precisa_escolher()
  // is false and the cycle proceeds in full, as always. app.c opens the choice screen
  // and calls sync_iniciar() again as soon as there is a choice.
  if (perfis_precisa_escolher()) {
    printf("[sync] ciclo interrompido: %d perfis e nenhum escolhido nesta TV\n",
           perfis_n());
    fflush(stdout);
    snprintf(resumo, sizeof resumo, "aguardando escolha de perfil");
    cicloInterrompido = 1;
    estado = SYNC_PRONTO;
    fioPronto = 1;
    return NULL;
  }
  // Read AFTER the gate: when the person answers while perfis_puxar
  // is still in flight, this cycle already proceeds with the chosen profile.
  perfilDoCiclo = perfis_ativo();
  puxarAddons();
  // THE ADDONS ARE THE CYCLE'S SECOND RPC, AND WERE APPLIED ON ITS LAST LINE.
  //
  // MEASURED ON THE C9, at startup with an account: the account's addons arrive in ~2 s and
  // were applied at t=28 s, because sync_passo only looks at the buffer when
  // `fioPronto` — and `fioPronto` is the end of rodar(), after puxarSoLeitura(),
  // which makes seven RPCs. The effect was not delay, it was REDONE WORK: the
  // discovery started at t=0.8 s with the LOCAL addons, spent 24 s (14 s of
  // Trakt in series + 7 s of manifests) to publish the home, and then this cycle's
  // `remontar` threw everything away and redid it with the account's 7 addons,
  // finishing at t=40 s. Two complete rounds, and the first was useless —
  // in a distributed package it does not even have a local addon to use.
  //
  // Publishing here, the remontar happens with ~1.5 s of work thrown away instead
  // of 27 s.
  //
  // ONLY WHEN THERE IS NO PENDING LOCAL CHANGE. With `sujoAddons`, the old order is
  // the right one: `empurrarAddons` (below) sends THIS TV's list, with the
  // addon the person just turned on, and only then is the account's list
  // applied. Anticipating there would overwrite the choice before it was sent,
  // and the person would see their own tap disappear.
  if (temAddonsRem && !sujoAddons) addonsCedo = 1;
  puxarPlugins();
  if (temPluginsRem) pluginsCedo = 1;
  if (nuvem_freio_ativo()) {
    snprintf(resumo, sizeof resumo, "conta indisponível; usando fontes salvas");
    estado = SYNC_FALHOU;
    fioPronto = 1;
    return NULL;
  }
  puxarCredenciais();
  if (nuvem_freio_ativo()) {
    snprintf(resumo, sizeof resumo, "conta indisponível; usando dados salvos");
    estado = SYNC_FALHOU;
    fioPronto = 1;
    return NULL;
  }
  syncprog_puxar();
  if (nuvem_freio_ativo()) {
    snprintf(resumo, sizeof resumo, "conta indisponível; usando dados salvos");
    estado = SYNC_FALHOU;
    fioPronto = 1;
    return NULL;
  }
  puxarSoLeitura();
  if (nuvem_freio_ativo()) {
    snprintf(resumo, sizeof resumo, "conta indisponível; usando dados salvos");
    estado = SYNC_FALHOU;
    fioPronto = 1;
    return NULL;
  }
  // Push AFTER pull, like the web's startupSyncService: pulling after
  // pushing would make the device overwrite with what it itself sent.
  // What was pulled is NOT applied here, but in sync_passo, on the main thread — and
  // there the rule is "local pending wins": what was watched between the pull and the
  // push does not go back.
  // THE PERSON SWITCHED PROFILE IN THE MIDDLE OF THE CYCLE: nothing goes up. Each push carries
  // p_profile_id = perfis_ativo() (now the NEW profile), but the stitch's base
  // (the settings blob, the addon list) came from the PREVIOUS profile — going up
  // would be writing profile 1 into profile 2 on the account. sync_passo discards what
  // was pulled and asks for the right round.
  if (perfis_ativo() != perfilDoCiclo) {
    printf("[sync] perfil trocado no meio do ciclo (%d -> %d): nada sobe\n",
           perfilDoCiclo, perfis_ativo());
    fflush(stdout);
    snprintf(resumo, sizeof resumo, "perfil trocado; sincronizando de novo");
    estado = SYNC_PRONTO;
    fioPronto = 1;
    return NULL;
  }
  if (sujoAddons) empurrarAddons();
  // AFTER puxarSoLeitura, for the same reason as the addons and with an aggravating factor:
  // the stitch's base is the blob that just arrived. See empurrarAjustes.
  empurrarAjustes();
  // Always, not only when `sujoProgresso`: rows migrated from the old format
  // are born pending without anyone having marked anything.
  if (syncprog_empurrar() >= 0) sujoProgresso = 0;

  // Picked here rather than through i18n(): this runs off the UI thread, and
  // the counts make the final string impossible to match as a table key.
  snprintf(resumo, sizeof resumo,
           ajustes_idioma_ingles()
             ? "%d addons · %d in progress · %d watched · %d in list · %d collections%s"
             : "%d addons · %d progressos · %d vistos · %d na lista · %d coleções%s",
           nAddonsRem, syncprog_puxadas(), cVistos < 0 ? 0 : cVistos,
           cBiblio < 0 ? 0 : cBiblio, cColecoes < 0 ? 0 : cColecoes,
           temTraktRem ? " · Trakt" : "");
  if (falhaAddons || falhaPlugins) {
    // Whole sentences, not a "%s" format: this runs off the UI thread, so the
    // text is translated when drawn, and only a complete string matches a key.
    snprintf(resumo, sizeof resumo, "%s",
             falhaAddons && falhaPlugins ? "falha ao atualizar addons e plugins; nova tentativa em breve" :
             falhaAddons ? "falha ao atualizar addons; nova tentativa em breve" :
                           "falha ao atualizar plugins; nova tentativa em breve");
    estado = SYNC_FALHOU;
  } else estado = SYNC_PRONTO;
  fioPronto = 1;
  return NULL;
}

// THE LOCAL ORDER DOES NOT DEPEND ON THE NETWORK, AND ALSO DOES NOT DEPEND ON THE THREAD (#125).
//
// This used to live AFTER `if (fioVivo) return` in sync_iniciar. Startup with
// a multi-profile account calls sync_iniciar with the saved profile, the thread stops at
// "cycle interrupted" waiting for the question, and the person answers. If they
// answer before sync_passo sees the thread finish — the question opens from the profile
// cache on the first frame, and perfis_puxar is still on the network —, the
// chosen profile's sync_iniciar returned on the first line: the chosen profile's
// cache was never read, and the home stayed in the saved profile's order (or the
// default) until the account blob arrived and reordered everything. MEASURED in
// tests/syncordem.sh, session 5: saved 1, picks 2 with the thread alive -> no
// "ordem restaurada ... (perfil 2)", and afterwards "3 na ordem da conta" + "ordem
// guardada" — the same pair of lines as the field logs.
//
// Restore also before the brake, as before: on a boot after an update, with no
// internet or with the server paused, the Home still needs to open with the
// choice that was already on the device.
//
// REBUILD ALSO WHEN THE NEW PROFILE HAS NO CACHE, if there was an order in
// memory: catordem_cache_carregar forgets the previous order before reading, and the
// home would stay drawn in the OTHER profile's order until the network answered.
static void restaurarOrdemLocal(void) {
  int tinha, mudou;
  if (!sessao_logada() || catordemCachePerfil == perfis_ativo()) return;
  tinha = catordem_tem_ordem();
  mudou = catordem_cache_carregar(perfis_ativo(), sessao_usuario());
  catordemCachePerfil = perfis_ativo();
  if (mudou || tinha) desc_remontar_fileiras();
}

void sync_iniciar(void) {
  restaurarOrdemLocal();
  if (!sessao_logada()) return;
  restaurarFontesCache();
  // A REQUEST WITH THE THREAD ALIVE IS NOT LOST. Returning quietly left a hole: the
  // thread that was in flight may be precisely the one interrupted by the profile
  // question, and then the chosen profile's complete cycle only started with
  // sync_periodico, five minutes later (the interrupted cycle sets
  // SYNC_PRONTO and counts as `ultimoOk`). sync_passo decides, when the thread
  // finishes, whether another round is needed.
  if (fioVivo) { pedidoComFioVivo = 1; return; }
  pedidoComFioVivo = 0;
  if (nuvem_freio_ativo()) return;
  cicloInterrompido = 0;
  perfilDoCiclo = perfis_ativo();
  estado = SYNC_RODANDO;
  fioPronto = 0;
  if (pthread_create(&fio, NULL, rodar, NULL) == 0) { pthread_detach(fio); fioVivo = 1; }
  else { estado = SYNC_FALHOU; snprintf(resumo, sizeof resumo, "sem fio para sincronizar"); }
}

// One automatic cycle, if the interval has passed. Returns 1 when it fired.
// Separate from sync_passo because the caller knows whether the time is right: during
// playback it is NOT — a burst of HTTP in the middle of the video competes for CPU and network
// with the decoder, and a picture stutter costs more than 5 minutes of
// progress delay.
int sync_periodico(unsigned agoraMs) {
  if (!sessao_logada() || fioVivo) return 0;
  if (nuvem_freio_ativo()) return 0;
  // With no successful cycle yet, whoever calls sync_iniciar is in charge
  // — there is no point insisting on top of a failure that the brake is already holding.
  if (estado == SYNC_FALHOU) {
    if (agoraMs - ultimoErro < 30000u) return 0;
    sync_iniciar();
    return 1;
  }
  if (!ultimoOk) return 0;
  if (agoraMs - ultimoOk < SYNC_INTERVALO_MS) return 0;
  sync_iniciar();
  return 1;
}

void sync_passo(unsigned agoraMs) {
  restaurarFontesCache();
  // The profiles screen's cycle finished. Apply only the group whose origin
  // matches the confirmed profile (including inheritance from the primary).
  if (addonsAntesProntos && !perfis_precisa_escolher() &&
      sessao_logada()) {
    int q, fonte = perfis_ativo_addons();
    if (!sujoAddons && !strcmp(donoAddonsAntes, perfis_dono()))
      for (q = 0; q < nAddonsAntes; q++)
        if (addonsAntes[q].perfil == fonte && addonsAntes[q].n > 0) {
          int perfilAnterior = addons_perfil_da_lista();
          int mudou = addons_definir_lista(addonsAntes[q].lista, addonsAntes[q].n);
          addons_marcar_da_conta(perfis_ativo());
          if (mudou) desc_repetir_addons();
          if (mudou || perfilAnterior != perfis_ativo()) desc_refazer_continuar();
          break;
        }
    memset(addonsAntes, 0, sizeof addonsAntes);
    nAddonsAntes = addonsAntesProntos = 0;
    donoAddonsAntes[0] = 0;
  }
  // BEFORE THE `fioPronto` GATE: see the comment in rodar(). The rest of the
  // cycle is still applied all at once, at the end — only the addons go
  // ahead, because only they change WHAT the discovery will fetch.
  if (addonsCedo) {
    addonsCedo = 0;
    if (temAddonsRem && perfilDoCiclo == perfis_ativo()) {
      // _addons: the round that has not read the list yet (the startup and
      // profile choice case) answers the request by itself, without being thrown away.
      // The list is valid for pruning rows ONLY AFTER being marked as this
      // profile's — and before desc_repetir_addons, so the round it triggers
      // can already prune. See addons_marcar_da_conta.
      { int perfilAnterior = addons_perfil_da_lista();
        int mudou = addons_definir_lista(addonsRem, nAddonsRem);
        if (nAddonsRem > 0) addons_marcar_da_conta(perfilDoCiclo);
        if (mudou) desc_repetir_addons();
        if (nAddonsRem > 0 && (mudou || perfilAnterior != perfis_ativo()))
          desc_refazer_continuar(); }
      temAddonsRem = 0;
    }
  }
  // Local repositories and the ones that came from the account stay available even if
  // library, history or settings are still syncing.
  if (pluginsCedo) {
    pluginsCedo = 0;
    if (temPluginsRem && perfilDoCiclo == perfis_ativo()) {
      plugins_local_perfil(perfis_dono(), perfis_ativo_plugins());
      plugins_definir_lista(pluginsRem, nPluginsRem);
      temPluginsRem = 0;
    }
  }
  // ALSO BEFORE THE GATE, and for a different reason than the addons': the
  // discovery republishes the whole catalog several times per cycle
  // (cat_definir_tudo), and each republication erases the items the account
  // added. Without this line the account Library worked from the end of the sync
  // until the end of the discovery and then emptied itself — an
  // intermittent and silent defect, which is the worst kind this area produces.
  //
  // Cost in the common case: an integer comparison (cat_n) and a 16-byte strcmp.
  // Nothing is redone while the catalog is the same.
  contalib_reconciliar();
  if (!fioVivo || !fioPronto) return;
  fioVivo = 0;
  fioPronto = 0;
  if (estado == SYNC_FALHOU) ultimoErro = agoraMs;

  // THE WHOLE CYCLE BELONGS TO ONE PROFILE. Switching profile with the thread in flight (the
  // person enters 1 and goes back to 2 before the cycle ends) made profile 1's cycle
  // be applied to 2: collections, library, watched, Trakt credential and
  // PROGRESS — prog_aplicar_remoto writes with perfis_ativo(), so 1's rows
  // went into the file as if they were 2's and 2's "Continue watching"
  // became 1's (measured on the owner's C9, 24/09: 103 rows accepted).
  // Discard everything and ask for the right profile's round; what was already on screen
  // is the new profile's (invalidarPerfil in app.c).
  if (!cicloInterrompido && perfilDoCiclo != perfis_ativo()) {
    printf("[sync] ciclo do perfil %d descartado: o perfil ativo agora e %d\n",
           perfilDoCiclo, perfis_ativo());
    fflush(stdout);
    temAddonsRem = 0;
    temPluginsRem = 0;
    temTraktRem = 0; traktTok[0] = 0;
    temTmdb = temMdb = 0;
    free(catHomeBlob); catHomeBlob = NULL; temCatHomeBlob = 0;
    free(colBlob);     colBlob = NULL;     temColBlob = 0;
    free(bibBlob);     bibBlob = NULL;     temBibBlob = 0;
    free(vistosBlob);  vistosBlob = NULL;  temVistosBlob = 0;
    temAjustesBlob = 0;
    syncprog_esquecer();
    pedidoComFioVivo = 0;
    sync_iniciar();
    return;
  }

  // A credential that changes the catalog's CONTENT forces a rebuild. It applies
  // to Trakt (own rows) and to addons (they are the catalogs' source).
  // The TMDB and mdblist keys only enrich what is already there.
  // TWO SIGNALS, and not one. `remontar` lumped together four causes with very
  // different costs: addons and Trakt change WHAT TO FETCH and require a new network
  // cycle; catalog order and collections change only WHICH ROWS EXIST and in what
  // sequence — no item changes. Triggering desc_repetir() because of the last two
  // redid Trakt and all the manifests for nothing, and since the new cycle
  // publishes a different set from the previous one, the home loaded one catalog,
  // swapped it for another and only then settled on the final order.
  { int remontar = 0, soFileiras = 0, soAddons = 0;
  // ONLY REBUILD WHEN THE LIST ACTUALLY CHANGED. Setting `remontar` because the
  // response arrived caused a complete discovery cycle every five minutes
  // with an identical list — see listaIgual in addons.c.
  if (temAddonsRem) {
    int perfilAnterior = addons_perfil_da_lista();
    if (addons_definir_lista(addonsRem, nAddonsRem)) soAddons = 1;
    // The other profile's cycle was already discarded above: this list is the active one's.
    if (nAddonsRem > 0) addons_marcar_da_conta(perfilDoCiclo);
    if (nAddonsRem > 0 && (soAddons || perfilAnterior != perfis_ativo()))
      desc_refazer_continuar();
    temAddonsRem = 0;
  }
  if (temPluginsRem) {
    plugins_local_perfil(perfis_dono(),perfis_ativo_plugins());
    plugins_definir_lista(pluginsRem,nPluginsRem);
    temPluginsRem=0;
  }
  // A link made ON THIS TV beats what the account sends: the server does not accept the
  // push of "trakt" (400 22023), so the account's row may be an old, expired
  // token — applying it over the new one returned 401 on everything right
  // after the person had just authorized.
  // "ON THIS TV" MEANS "THIS PROFILE ON THIS TV": the local link is per profile
  // (trakt-p<N>.txt, traktauth.c) and traktauth_estado() is the active profile's. The
  // account credential of this cycle is also the active profile's — another
  // profile's cycle was already discarded above —, so profile 2 without a local link receives
  // THEIR account's Trakt, and never profile 1's local link.
  // THE SAME CREDENTIAL AGAIN DOES NOT REBUILD. The account sends the Trakt token on
  // EVERY cycle, and `remontar` was always set: one desc_repetir per sync — every
  // five minutes a whole network cycle, and at startup the in-flight assembly
  // discarded ("remontagem pedida no meio") over a credential it was
  // already using.
  if (temTraktRem)  { if (traktauth_estado() != TRA_LIGADO) {
                        if (!trakt_credencial_igual(traktTok, nuvem_trakt_cliente())) {
                          trakt_definir(traktTok, nuvem_trakt_cliente()); remontar = 1; } }
                      else printf("[sync] trakt: vinculo local mantido, credencial da conta ignorada\n");
                      temTraktRem = 0; }
  if (temTmdb)      { desc_tmdb_definir(tmdbKey);   temTmdb = 0; }
  if (temMdb)       { extras_definir_chave(mdbKey); temMdb = 0; }
  // The home's order goes into the SAME remontar, and only when it actually CHANGED.
  // One rebuild per sync cycle would cost the whole home every 5 minutes,
  // and this TV's jank baseline has no room for that; two rebuilds in the same
  // frame (addons and order) would cost double for nothing.
  if (temCatHomeBlob && catHomeBlob) {
    if (catordem_ler(catHomeBlob)) {
      catordem_cache_gravar(perfis_ativo(), sessao_usuario(), catHomeBlob);
      if (catordem_tem_ocultar_nao_lancados())
        ajustes_definir_ocultar_nao_lancados(catordem_ocultar_nao_lancados());
      // `hide_catalog_underline` is read and NOT applied: there is no catalog
      // underline drawn in this app. Reading it already avoids confusing "the account did not
      // send it" with "the account sent false" when the row gets a label.
      soFileiras = 1;
    }
    free(catHomeBlob);
    catHomeBlob = NULL;
    temCatHomeBlob = 0;
  }
  if (temColBlob && colBlob) {
    if (col_definir_json(colBlob) > 0) soFileiras = 1;
    free(colBlob); colBlob = NULL; temColBlob = 0;
  }
  // THE ACCOUNT'S LIBRARY. Reading and applying are separate steps on purpose:
  // contalib_ler_biblioteca may REFUSE the response (empty remote list with a
  // stored list — section 1.6, rule 1), and in that case what is already in the
  // catalog stays where it is.
  //
  // It does NOT set `remontar` nor `soFileiras`: the account's items go at the end of the
  // item vector and neither create nor reorder any row. Asking for a
  // rebuild here would cost the entire network cycle for nothing, every five
  // minutes — it was the mistake the catalog order already made in this file.
  //
  // WHAT THIS STILL DOES NOT DO, written down so it is not a surprise: removing a title
  // with the detail's "+" talks to TRAKT (app.c), not to the account. The row
  // stays in `sync_pull_library` and comes back on the next cycle. Closing that
  // requires `sync_push_library`, which this app does not have — and cannot gain it
  // just like that: a push of the LOCAL list before the first pull arrives
  // would send a short list and erase items on the person's other devices
  // (section 1.6, rule 2). The right path is a DELETE push by key, as
  // `sync_delete_watched_items` does with watched.
  if (temBibBlob && bibBlob) {
    if (contalib_ler_biblioteca(bibBlob) > 0) contalib_aplicar_catalogo();
    free(bibBlob); bibBlob = NULL; temBibBlob = 0;
  }
  // THE ACCOUNT'S WATCHED, and only when Trakt is NOT live.
  //
  // It is what the web does: `shouldUseSupabaseWatchProgressSync` in
  // js/core/profile/watchedItemsSyncService.js skips this whole sync
  // when a provider (Trakt or Simkl) is chosen. The reason here is concrete: Trakt's
  // history is written by the app itself when the person marks something on the
  // TV (trakt.c, cat_historico_definir_id after the 2xx), and an old account row
  // applied on top would undo that mark on the next cycle — the person
  // would unmark a title and it would come back marked on its own.
  //
  // Without Trakt, this is the ONLY source of "watched" the app has, and until now
  // it did not exist: it was the same complaint from the issue from another angle.
  if (temVistosBlob && vistosBlob) {
    if (contalib_ler_vistos(vistosBlob) > 0 && !trakt_ativo())
      contalib_aplicar_vistos();
    free(vistosBlob); vistosBlob = NULL; temVistosBlob = 0;
  }
  // Network only when what to fetch changes. When both change in the same
  // cycle, the network cycle already rebuilds the rows at the end — there is nothing to add.
  // A new credential asks for the whole round again (the Trakt already read is the old one);
  // only the addon list, not always — see desc_repetir_addons.
  if (remontar) desc_repetir();
  else if (soAddons) desc_repetir_addons();
  else if (soFileiras) desc_remontar_fileiras(); }
  if (temAjustesBlob && ajustesBlob) {
    ajustes_aplicar_blob(ajustesBlob);
    // THE BLOB IS NOT FREED HERE (changed in #85): it is the base of the stitch that
    // goes up on the next cycle. Whoever frees it is the next pull, which replaces it,
    // and logout.
    temAjustesBlob = 0;
    aplicarAjustes = 0;   // from here on, what the person changes on the TV stays
  }
  // Account progress: progresso.c decides row by row (local pending wins,
  // otherwise the newest), keeps even what has no title in the catalog yet, and
  // the catalog receives only what was accepted.
  // A newly accepted one rebuilds the row: without this, what the phone watched only showed up
  // in "Continue watching" on the next discovery cycle (issue #38).
  if (syncprog_aplicar(NULL) > 0) desc_refazer_continuar();
  if (estado == SYNC_PRONTO) ultimoOk = agoraMs;
  // THE ROUND THAT WAS REQUESTED WITH THE THREAD ALIVE. Only when it serves a purpose: the
  // cycle that just ended stopped at the profile question (and the question has already been
  // answered) or pulled for a profile that is no longer the active one. When the
  // person answers during perfis_puxar, the cycle itself proceeds in full with the
  // chosen profile — repeating there would be the network cycle twice for nothing.
  if (pedidoComFioVivo) {
    pedidoComFioVivo = 0;
    if ((cicloInterrompido && !perfis_precisa_escolher()) ||
        (!cicloInterrompido && perfilDoCiclo != perfis_ativo()))
      sync_iniciar();
  }
}

SyncEstado  sync_estado(void)      { return estado; }
const char *sync_resumo(void)      { return resumo; }
unsigned    sync_ultimo_ok(void)   { return ultimoOk; }
void        sync_sujar_progresso(void) { sujoProgresso = 1; }
void        sync_sujar_addons(void)    { sujoAddons = 1; }
// Provider that the server refused with "Unsupported provider credential": today's
// server does not store trakt/simkl, and the response does not change until the app
// restarts. Asking again at every token renewal was a 400 in the log per
// cycle, always the same. Notes the provider and stops asking this session; the
// link remains valid on this TV, stored on disk.
#define SY_CRED_RECUSADAS 4
static char credRecusada[SY_CRED_RECUSADAS][16];
static int nCredRecusadas;

static int credJaRecusada(const char *provider) {
  int i;
  for (i = 0; i < nCredRecusadas; i++)
    if (!strcmp(credRecusada[i], provider)) return 1;
  return 0;
}

int sync_empurrar_credencial(const char *provider, const char *credJson) {
  Jsw w;
  char *r;
  int st = 0, ok;
  if (!sessao_logada() || !provider || !*provider || !credJson || !*credJson) return 0;
  // -1, como qualquer recusa 4xx: quem chamou encerra a pendencia.
  if (credJaRecusada(provider)) return -1;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", perfis_ativo());
  jsw_cs(&w, "p_origin_client_id", dados_cliente_id());
  jsw_chave(&w, "p_credentials");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "provider", provider);
  jsw_chave(&w, "credential_json");
  jsw_bruto(&w, credJson);
  jsw_obj_fim(&w);
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  r = sessao_rpc("sync_push_provider_credentials", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = ok2xx(r, st) ? 1 : (st >= 400 && st < 500 ? -1 : 0);
  if (!ok2xx(r, st)) {
    printf("[sync] push de credencial %s falhou (HTTP %d): %.200s\n", provider, st, r ? r : "");
    if (st == 400 && r && strstr(r, "Unsupported provider") && nCredRecusadas < SY_CRED_RECUSADAS) {
      snprintf(credRecusada[nCredRecusadas++], sizeof credRecusada[0], "%s", provider);
      printf("[sync] servidor nao aceita credencial %s: nao tento de novo nesta sessao\n", provider);
    }
  } else printf("[sync] credencial %s guardada na conta\n", provider);
  free(r);
  return ok;
}

void sync_reaplicar_ajustes(void) {
  // The account or the active profile changed: release the pins of both groups so that each
  // surface then publishes the set belonging to the new context.
  cachearte_limpar_referencias();
  aplicarAjustes = 1;
  // The account sends again: local protection stops applying until the person touches something.
  dados_apagar(SY_AJUSTES_LOCAIS);
  // AND THE UPWARD PENDING GOES WITH IT. This function is called on entering and when
  // SWITCHING PROFILE: a pending change from the previous profile pushed after the switch
  // would write one profile's values into the other's blob. The one in charge now is the
  // account; the person touching again marks again.
  sujoAjustes = 0;
  // The old base belongs to the old profile. Releasing it here also prevents a push in the
  // first cycle from stitching over another profile's blob.
  free(ajustesBlob);
  ajustesBlob = NULL;
  temAjustesBlob = 0;
}

void sync_proteger_ajustes_locais(void) {
  aplicarAjustes = 0;
  dados_gravar(SY_AJUSTES_LOCAIS, "1\n");
  // AND MARKS FOR UPLOAD (#85). The two things go together on purpose: the
  // protection holds the account blob UNTIL the push happens, and the push is what
  // resolves the divergence at the source. If the push works, the two say the same
  // thing; if the server lacks the function or the network is down, the protection
  // remains the only defense — and that is why it was not removed.
  sujoAjustes = 1;
}

void sync_esquecer_usuario(void) {
  // The order matters little, but the SET does not: each line here corresponds to
  // something that survived logout.
  catordem_esquecer();
  catordem_cache_esquecer();
  catordemCachePerfil = -1;
  pedidoComFioVivo = 0;
  homeestado_esquecer();
  cachearte_limpar_referencias();
  // THE CATALOG CACHE TOO. It stores the assembled catalog of the account that
  // left — watchlist, continue watching, friends feed with name and avatar —
  // and, worse, the `base` of each row, which in Xperience carries a JWT inside
  // the path (catalogo.h:236). Without this line, the next opening showed the
  // home of whoever left until the network replaced it, with their credential on disk.
  //
  // The cache also refuses itself for not matching the user in the header,
  // but refusing only serves whoever OPENS; deleting is what takes the file off the device.
  cat_apagar_cache();
  // The map of watched episodes belongs to the account that left, like everything else.
  vistoep_esquecer();
  free(catHomeBlob);
  catHomeBlob = NULL;
  temCatHomeBlob = 0;
  // The library and watched of the previous account. On a living-room TV this is not a
  // detail: without this line, the next person to log in would see the saved movies list
  // of whoever left on their Library screen.
  contalib_esquecer();
  // THE LOCAL LIST OF SAVED, for the same reason as the line above and with an aggravating factor:
  // it does not depend on any account to exist, so without this call it
  // would survive logout on disk and the next person would open the BLUE key's panel
  // with the movies of whoever left.
  salvos_esquecer();
  // The Explore taste map is derived from the history of whoever left.
  mapa_esquecer();
  // AND THE AGENDA: the calendar and reminders are the series list of whoever
  // left, with the day each one returns. Same argument as the saved ones, and with the
  // aggravating factor that the Agenda screen shows that whole list at once.
  agenda_esquecer();
  // And the guide's program reminders, for the same reason.
  lembrete_esquecer_todos();
  // AND THE RECOMMENDATIONS, for the same reason with an aggravating factor of their own: they carry
  // the NAME of whoever sent them. Without this line the next person to log in would open
  // the Social tab with the friends list of whoever left.
  recomenda_esquecer();
  // AND EACH TITLE'S REMEMBERED SOURCE. It is not exactly a secret, but it says
  // what the person watched and in what language — and, like the saved list, it
  // does not depend on any account to exist, so without this line it would
  // survive logout on disk and would start dictating playback for the
  // next person.
  fontepref_esquecer();
  // AND THE ART PICKED BY HAND (#142): it says what the person opened and kept, and
  // without this line the next account would inherit the photos of whoever left.
  arteesc_esquecer();
  // AND RECENT SEARCHES. They do not go up to the account (they are this device's), but they are
  // what the person looked for — the next one to log in would open Search with the list
  // of whoever left in the pills, one OK away from redoing each one.
  buscasrec_esquecer();
  free(bibBlob);    bibBlob = NULL;    temBibBlob = 0;
  free(vistosBlob); vistosBlob = NULL; temVistosBlob = 0;
  // colBlob was missing from this list since it was created, next to a
  // catHomeBlob that was already being freed. A cycle that ended right before logout
  // left the previous account's collections waiting for the next sync_passo, which
  // would apply them in the next session.
  free(colBlob);    colBlob = NULL;    temColBlob = 0;
  addons_esquecer();
  desc_esquecer();   // releases the manifest cache of the account that left
  debrid_esquecer();
  // The IPTV portal goes along too, and it has to: the MAC authenticates the subscription of
  // WHOEVER LEFT. Leaving the file on the device would hand that person's paid access
  // to the next one who logged in on this TV.
  stalker_esquecer();
  xtream_esquecer();   // same reason: user and password are the subscription of whoever left
  trakt_esquecer();
  // The stored URLs may contain addon credentials. Delete the copy for
  // all of this account's profiles on logout, like the active list above.
  if (perfis_dono()[0]) {
    char arquivo[150];
    int p;
    for (p = 1; p <= CONTA_PERFIL_MAX; p++) {
      nomeCache(arquivo, sizeof arquivo, "addons-cache", perfis_dono(), p);
      dados_apagar(arquivo);
      nomeCache(arquivo, sizeof arquivo, "plugins-cache", perfis_dono(), p);
      dados_apagar(arquivo);
    }
  }
  perfis_esquecer();
  plugins_esquecer();
  prog_esquecer_tudo();
  syncprog_esquecer();

  // The boxes the thread fills too: a cycle that ended right before
  // logout would apply the previous account's addons on the next sync_passo.
  memset(addonsRem, 0, sizeof addonsRem);
  nAddonsRem = 0; temAddonsRem = 0; addonsCedo = 0;
  memset(addonsAntes, 0, sizeof addonsAntes);
  nAddonsAntes = addonsAntesProntos = 0;
  donoAddonsAntes[0] = 0;
  nPluginsRem = 0; temPluginsRem = 0; pluginsCedo = 0;
  cachePerfil = -1; cacheDono[0] = 0;
  addonsRemCortados = 0;
  traktTok[0] = 0; temTraktRem = 0;
  memset(tmdbKey, 0, sizeof tmdbKey); temTmdb = 0;
  memset(mdbKey, 0, sizeof mdbKey);   temMdb = 0;
  cVistos = cBiblio = cColecoes = 0;
  temAjustesPerfil = temCatHome = 0;
  estado = SYNC_PARADO;
  ultimoOk = 0;
  ultimoErro = 0;
  sujoProgresso = 0; sujoAddons = 0; sujoAjustes = 0;
  free(ajustesBlob);
  ajustesBlob = NULL;
  temAjustesBlob = 0;
  aplicarAjustes = 1;
  dados_apagar(SY_AJUSTES_LOCAIS);
  snprintf(resumo, sizeof resumo, "sem conta");
  printf("[sync] dados do usuario apagados deste aparelho\n");
}

void        sync_encerrar(void)    { }
