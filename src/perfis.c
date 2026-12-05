#include "perfis.h"
#include "sessao.h"
#include "nuvem.h"
#include "dados.h"
#include "fileiras.h"   /* fil_definir_perfil: the row choice is per profile */
// fontepref_definir_perfil DECLARED BY HAND, and not by #include: fontepref.h
// pulls in streams.h, which pulls in SDL, and tests/perfilsel.sh compiles perfis.c ALONE
// (with js.c and jsw.c) precisely to prove that the profile rule doesn't depend
// on SDL or the network. An include here would break that test without anything on this
// screen having changed. The remembered source is per profile for the same reason the
// rows are — see fontepref.h.
void fontepref_definir_perfil(int perfil);
// Same reason (arteescolha.h doesn't pull in SDL, but it stays in the same mold).
void arteesc_definir_perfil(int perfil);
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>

#define ARQ_ATIVO "perfil.txt"
#define ARQ_LISTA "perfis.txt"

static ContaPerfil lista[CONTA_PERFIL_MAX];
static int n;
static char dono[64];
static int ativo = 1;
// CHOSEN IS PER SESSION, SAVED IS ON DISK — and the difference between the two is the whole
// behavior change of this screen.
//
// Before there was only `escolhido`, and perfis_carregar_ativo() turned it on when reading
// perfil.txt: the screen appeared ONCE PER INSTALLATION and never again. On a
// living-room TV that means whoever turns on the device silently inherits the profile of
// whoever turned it off — and since `p_profile_id` goes in almost every RPC, the app starts
// WRITING progress to the other person's profile without ever having asked.
//
// Now `escolhido` is zeroed at every startup (the question holds once per session) and
// `gravado` records that there is an answer from yesterday — which is what lets
// Back dismiss the screen without choosing anything, and what makes the cursor be born on the
// right profile.
static int escolhido;      // 1 after the user decided IN THIS session
static int gravado;        // 1 when perfil.txt existed at startup

static void lerDono(void) {
  char *r;
  int st = 0;
  if (dono[0]) return;
  r = sessao_rpc("get_sync_owner", "{}", &st);
  if (r && st >= 200 && st < 300) {
    // MEASURED: the response is a RAW JSON string — "441bf572-…" — and not an
    // object. js_texto doesn't work here; the value is between the quotes of the
    // whole body.
    const char *a = strchr(r, '"');
    const char *b = a ? strchr(a + 1, '"') : NULL;
    if (a && b && b > a + 1 && (size_t)(b - a - 1) < sizeof dono) {
      memcpy(dono, a + 1, (size_t)(b - a - 1));
      dono[b - a - 1] = 0;
    }
  }
  free(r);
  if (!dono[0]) {
    // Without the owner, reading the addons table has nothing to filter by. Falling back
    // to the token's `sub` is the correct approximation: in an account that isn't
    // shared the two are the same thing.
    snprintf(dono, sizeof dono, "%s", sessao_usuario());
    printf("[perfis] get_sync_owner nao respondeu; usando o sub do token\n");
  }
}

// --- DISK CACHE OF THE LIST --------------------------------------------------
//
// One line per profile, fields separated by TAB:
//
//   indice \t temPin \t primario \t usaAddons \t corHex \t nome \t avatar \t fundo
//
// Line format and not JSON on purpose: it's the same style as perfil.txt and
// progresso.txt, it doesn't need the JSON reader on the startup path, and a file
// truncated in half costs ONE line, not the whole file.
//
// TAB is the separator because none of the fields can contain it: on writing,
// tabs and line breaks are replaced by spaces before writing. Without that, a profile
// name with a tab inside would shift all the following fields.
static void limpo(char *dst, size_t tam, const char *src) {
  size_t i = 0;
  if (!tam) return;
  for (; src && src[i] && i + 1 < tam; i++)
    dst[i] = (src[i] == '\t' || src[i] == '\n' || src[i] == '\r') ? ' ' : src[i];
  dst[i] = 0;
}

static void gravarCache(void) {
  // 8 profiles x (2 URLs of 300 + name + color + four numbers) fits with room to spare.
  char buf[8192];
  size_t p = 0;
  int i;
  if (n <= 0) return;
  for (i = 0; i < n && p < sizeof buf; i++) {
    char nome[64], av[300], fu[300], cor[10], aid[64];
    limpo(nome, sizeof nome, lista[i].nome);
    limpo(av, sizeof av, lista[i].avatarUrl);
    limpo(fu, sizeof fu, lista[i].fundoUrl);
    limpo(cor, sizeof cor, lista[i].corHex);
    limpo(aid, sizeof aid, lista[i].avatarId);
    p += (size_t)snprintf(buf + p, sizeof buf - p, "%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\t%d\t%s\n",
                          lista[i].indice, lista[i].temPin, lista[i].primario,
                          lista[i].usaAddonsDoPrimario, cor, nome, av, fu,
                          lista[i].usaPluginsDoPrimario, aid);
  }
  if (p >= sizeof buf) return;   // don't write a truncated file
  dados_gravar(ARQ_LISTA, buf);
}

// Reads a field up to the next TAB or end of line and advances `*p`.
static void campo(const char **p, char *dst, size_t tam) {
  const char *s = *p;
  size_t i = 0;
  while (*s && *s != '\t' && *s != '\n') {
    if (i + 1 < tam) dst[i++] = *s;
    s++;
  }
  if (tam) dst[i] = 0;
  if (*s == '\t') s++;
  *p = s;
}

static void lerCache(void) {
  char *b = dados_ler(ARQ_LISTA);
  const char *p;
  int novos = 0;
  if (!b) return;
  memset(lista, 0, sizeof lista);
  for (p = b; *p && novos < CONTA_PERFIL_MAX; ) {
    char num[16];
    ContaPerfil *d = &lista[novos];
    campo(&p, num, sizeof num); d->indice = atoi(num);
    campo(&p, num, sizeof num); d->temPin = atoi(num);
    campo(&p, num, sizeof num); d->primario = atoi(num);
    campo(&p, num, sizeof num); d->usaAddonsDoPrimario = atoi(num);
    campo(&p, d->corHex, sizeof d->corHex);
    campo(&p, d->nome, sizeof d->nome);
    campo(&p, d->avatarUrl, sizeof d->avatarUrl);
    campo(&p, d->fundoUrl, sizeof d->fundoUrl);
    if (*p && *p != '\n' && *p != '\r') {
      campo(&p, num, sizeof num); d->usaPluginsDoPrimario = atoi(num);
    }
    if (*p && *p != '\n' && *p != '\r') campo(&p, d->avatarId, sizeof d->avatarId);
    while (*p == '\n' || *p == '\r') p++;
    // A line without an index is garbage (file from another version, interrupted write):
    // skipping a line is better than giving up on the whole file.
    if (d->indice > 0) novos++;
    else memset(d, 0, sizeof *d);
  }
  free(b);
  if (novos > 0) {
    n = novos;
    printf("[perfis] %d perfil(is) do cache: a tela de escolha ja pode abrir\n", n);
  }
}

// --- OFFICIAL AVATAR CATALOG -------------------------------------------------
//
// get_avatar_catalog returns 42 rows with `id` and `storage_path`
// ("avatar_lalo" -> "animals/bram-v1.png"), and the public image lives at
// <url>/storage/v1/object/public/avatars/<storage_path>. MEASURED: the RPC responds
// with the ANONYMOUS key, without a user token — the catalog is the same for
// everyone, so there is nothing to authorize.
//
// Fetched ONCE per session and kept whole: it's ~4 KB of JSON, and asking per
// profile would make the same call up to eight times at startup.
#define AV_MAX 64
typedef struct { char id[64], caminho[128], nome[64], categoria[32], corHex[10]; } AvatarCat;
static AvatarCat avCat[AV_MAX];
static _Atomic int nAvCat;
static int avCatTentado;
static pthread_mutex_t avCatTrava = PTHREAD_MUTEX_INITIALIZER;

static void avatarCatalogoCarregar(void) {
  char *r;
  int st = 0, total = 0;
  const char *p;
  pthread_mutex_lock(&avCatTrava);
  if (avCatTentado) { pthread_mutex_unlock(&avCatTrava); return; }
  avCatTentado = 1;
  r = nuvem_rpc_com("get_avatar_catalog", "{}", NULL, &st);
  if (!r || st < 200 || st >= 300) {
    if (st) printf("[perfis] catalogo de avatares: HTTP %d\n", st);
    free(r);
    avCatTentado = 0; // allow another attempt when opening the editor
    pthread_mutex_unlock(&avCatTrava);
    return;
  }
  for (p = js_raiz_array(r); p && total < AV_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    AvatarCat *a = &avCat[total];
    a->id[0] = a->caminho[0] = 0;
    js_texto(p, f, "id", a->id, sizeof a->id);
    js_texto(p, f, "storage_path", a->caminho, sizeof a->caminho);
    js_texto(p, f, "display_name", a->nome, sizeof a->nome);
    js_texto(p, f, "category", a->categoria, sizeof a->categoria);
    js_texto(p, f, "bg_color", a->corHex, sizeof a->corHex);
    if (a->id[0] && a->caminho[0]) total++;
  }
  free(r);
  atomic_store(&nAvCat,total);
  pthread_mutex_unlock(&avCatTrava);
  printf("[perfis] %d avatares oficiais no catalogo\n", total);
  fflush(stdout);
}

void perfis_carregar_avatares(void) { avatarCatalogoCarregar(); }

int perfis_avatares(PerfilAvatar *dst, int max) {
  int n = atomic_load(&nAvCat), total = n < max ? n : max;
  if (!dst || max <= 0) return 0;
  for (int i = 0; i < total; i++) {
    AvatarCat *a = &avCat[i];
    memset(&dst[i], 0, sizeof dst[i]);
    snprintf(dst[i].id,sizeof dst[i].id,"%s",a->id);
    snprintf(dst[i].nome,sizeof dst[i].nome,"%s",a->nome);
    snprintf(dst[i].categoria,sizeof dst[i].categoria,"%s",a->categoria);
    snprintf(dst[i].corHex,sizeof dst[i].corHex,"%s",a->corHex);
    snprintf(dst[i].url,sizeof dst[i].url,"%s/storage/v1/object/public/avatars/%s",
             nuvem_url(),a->caminho);
  }
  return total;
}

static int salvarPerfil(int alterar, const char *nome, const char *avatarId, const char *corHex) {
  char *r, *res;
  int st = 0, usado[7] = {0}, total = 0, novo = 0;
  const char *p;
  Jsw w;
  if (!nome || !nome[0]) return 0;
  r = sessao_rpc("sync_pull_profiles", "{}", &st);
  if (!r || st < 200 || st >= 300) { free(r); return 0; }
  { const char *q=r;
    while (*q == ' ' || *q == '\n' || *q == '\t' || *q == '\r') q++;
    if (*q != '[') { free(r); return 0; }
  }
  for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
    int idx = (int)js_num(p,js_fim(p),"profile_index",0);
    if (!idx) idx = (int)js_num(p,js_fim(p),"id",0);
    if (idx >= 1 && idx <= 6) usado[idx] = 1;
    total++;
  }
  // A transient empty response can't erase the profiles already seen in this
  // account: the push RPC receives the whole list and replaces the remote state.
  if ((alterar == 0 && total >= 6) || (total == 0 && n > 0) ||
      (alterar > 0 && (alterar > 6 || !usado[alterar]))) { free(r); return 0; }
  if (alterar) novo = alterar;
  else for (int i = 2; i <= 6; i++) if (!usado[i]) { novo = i; break; }
  if (!novo) { free(r); return 0; }
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w,"p_client_max_profiles",6);
  jsw_chave(&w,"p_profiles"); jsw_arr_ini(&w);
  for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char name[64]="", color[10]="#1E88E5", id[64]="", url[320]="";
    char bgId[64]="", bgUrl[320]="", flag[16];
    int idx = (int)js_num(p,f,"profile_index",0);
    if (!idx) idx = (int)js_num(p,f,"id",0);
    js_texto(p,f,"name",name,sizeof name);
    js_texto(p,f,"avatar_color_hex",color,sizeof color);
    js_texto(p,f,"avatar_id",id,sizeof id);
    js_texto(p,f,"avatar_url",url,sizeof url);
    js_texto(p,f,"profile_background_id",bgId,sizeof bgId);
    js_texto(p,f,"profile_background_url",bgUrl,sizeof bgUrl);
    if (idx == alterar) {
      snprintf(name,sizeof name,"%s",nome);
      if (avatarId) {
        snprintf(id,sizeof id,"%s",avatarId);
        url[0] = 0;
      }
      if (corHex && corHex[0]) snprintf(color,sizeof color,"%s",corHex);
    }
    jsw_obj_ini(&w);
    jsw_ci(&w,"profile_index",idx);
    jsw_cs(&w,"name",name);
    jsw_cs(&w,"avatar_color_hex",color);
    jsw_cs(&w,"avatar_id",id[0]?id:NULL);
    jsw_cs(&w,"avatar_url",url[0]?url:NULL);
    jsw_cs(&w,"profile_background_id",bgId[0]?bgId:NULL);
    jsw_cs(&w,"profile_background_url",bgUrl[0]?bgUrl:NULL);
    jsw_cb(&w,"uses_primary_addons",js_bruto(p,f,"uses_primary_addons",flag,sizeof flag)
           && !strcmp(flag,"true"));
    jsw_cb(&w,"uses_primary_plugins",js_bruto(p,f,"uses_primary_plugins",flag,sizeof flag)
           && !strcmp(flag,"true"));
    jsw_obj_fim(&w);
  }
  if (!alterar) {
    jsw_obj_ini(&w);
    jsw_ci(&w,"profile_index",novo);
    jsw_cs(&w,"name",nome);
    jsw_cs(&w,"avatar_color_hex",corHex && corHex[0]?corHex:"#1E88E5");
    jsw_cs(&w,"avatar_id",avatarId && avatarId[0]?avatarId:NULL);
    jsw_cs(&w,"avatar_url",NULL);
    jsw_cs(&w,"profile_background_id",NULL);
    jsw_cs(&w,"profile_background_url",NULL);
    jsw_cb(&w,"uses_primary_addons",0);
    jsw_cb(&w,"uses_primary_plugins",0);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w); jsw_obj_fim(&w);
  free(r);
  if (!jsw_texto_final(&w)) { jsw_livre(&w); return 0; }
  res = sessao_rpc("sync_push_profiles",jsw_texto_final(&w),&st);
  jsw_livre(&w);
  free(res);
  if (st < 200 || st >= 300) return 0;
  perfis_puxar();
  return novo;
}

int perfis_criar(const char *nome, const char *avatarId, const char *corHex) {
  return salvarPerfil(0, nome, avatarId, corHex);
}

int perfis_editar(int indice, const char *nome, const char *avatarId, const char *corHex) {
  return salvarPerfil(indice, nome, avatarId, corHex);
}

int perfis_definir_pin(int indice, const char *novo, const char *atual) {
  Jsw w;
  char *r;
  int st = 0;
  if (indice < 1 || !novo || strlen(novo) != 4) return 0;
  jsw_iniciar(&w); jsw_obj_ini(&w);
  jsw_ci(&w,"p_profile_id",indice);
  jsw_cs(&w,"p_pin",novo);
  if (atual && atual[0]) jsw_cs(&w,"p_current_pin",atual);
  jsw_obj_fim(&w);
  r = sessao_rpc("set_profile_pin",jsw_texto_final(&w),&st);
  jsw_livre(&w); free(r);
  if (st < 200 || st >= 300) return 0;
  perfis_puxar();
  return 1;
}

int perfis_remover_pin(int indice, const char *atual) {
  Jsw w;
  char *r;
  int st = 0;
  if (indice < 1 || !atual || strlen(atual) != 4) return 0;
  jsw_iniciar(&w); jsw_obj_ini(&w);
  jsw_ci(&w,"p_profile_id",indice);
  jsw_cs(&w,"p_current_pin",atual);
  jsw_obj_fim(&w);
  r = sessao_rpc("clear_profile_pin",jsw_texto_final(&w),&st);
  jsw_livre(&w); free(r);
  if (st < 200 || st >= 300) return 0;
  perfis_puxar();
  return 1;
}

// Builds the public URL of avatar `id`. Returns 1 when found.
static int avatarOficial(const char *id, char *dst, size_t tam) {
  int i;
  if (!id || !id[0] || !dst || !tam) return 0;
  avatarCatalogoCarregar();
  for (i = 0; i < atomic_load(&nAvCat); i++) {
    if (strcmp(avCat[i].id, id)) continue;
    snprintf(dst, tam, "%s/storage/v1/object/public/avatars/%s",
             nuvem_url(), avCat[i].caminho);
    return 1;
  }
  return 0;
}

int perfis_puxar(void) {
  char *r;
  int st = 0;
  const char *p;

  lerDono();

  r = sessao_rpc("sync_pull_profiles", "{}", &st);
  if (!r || st < 200 || st >= 300) { free(r); return n; }

  // An empty list does NOT erase what is already in memory: it's the same rule the web
  // app applies on every surface. An empty response may be a wrong profile, a badly
  // handled 401 or a server that is down, and none of those is "the user deleted the
  // profiles".
  { int novos = 0;
    ContaPerfil tmp[CONTA_PERFIL_MAX];
    memset(tmp, 0, sizeof tmp);
    for (p = js_raiz_array(r); p && novos < CONTA_PERFIL_MAX; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      double idx = js_num(p, f, "profile_index", 0);
      if (idx <= 0) idx = js_num(p, f, "id", 0);
      if (idx <= 0) continue;
      tmp[novos].indice = (int)idx;
      // "ContaPerfil %d" stayed here when the Perfil struct became ContaPerfil
      // to avoid colliding with the legacy trakt.h. The type changed name; what the
      // user reads didn't.
      if (!js_texto(p, f, "name", tmp[novos].nome, sizeof tmp[novos].nome))
        snprintf(tmp[novos].nome, sizeof tmp[novos].nome, "Perfil %d", (int)idx);
      js_texto(p, f, "avatar_url", tmp[novos].avatarUrl, sizeof tmp[novos].avatarUrl);
      // THE OFFICIAL AVATAR COMES BY ID, and not by URL. `avatar_url` is only
      // filled in for a photo the person uploaded; whoever chooses one of Nuvio's
      // avatars stores `avatar_id` ("avatar_lalo") and the image comes from the catalog.
      // See avatarOficial: it's an RPC, get_avatar_catalog, and not the table
      // `avatars` — it was by looking for the table that an old measurement
      // concluded there was no way to resolve the id, and the profiles all stayed
      // with the initial in a colored circle.
      js_texto(p, f, "avatar_id", tmp[novos].avatarId, sizeof tmp[novos].avatarId);
      if (!tmp[novos].avatarUrl[0] && tmp[novos].avatarId[0]) {
        if (!avatarOficial(tmp[novos].avatarId, tmp[novos].avatarUrl, sizeof tmp[novos].avatarUrl))
          // The profile ASKS for an avatar that the catalog doesn't have. Without this line the
          // circle falls back to the initial and nothing says why — indistinguishable from a
          // profile that never chose any avatar.
          printf("[perfis] avatar \"%s\" nao esta no catalogo\n", tmp[novos].avatarId);
      }
      js_texto(p, f, "profile_background_url", tmp[novos].fundoUrl,
               sizeof tmp[novos].fundoUrl);
      if (!js_texto(p, f, "avatar_color_hex", tmp[novos].corHex, sizeof tmp[novos].corHex))
        snprintf(tmp[novos].corHex, sizeof tmp[novos].corHex, "#1E88E5");
      { char b[16];
        // Without the field, profile 1 is the primary — it's the same rule as the web.
        tmp[novos].primario = js_bruto(p, f, "is_primary", b, sizeof b)
                              ? (strcmp(b, "true") == 0) : ((int)idx == 1); }
      { char b[16];
        // `uses_primary_addons`, NOT `uses_primary_plugins`. They are TWO different
        // columns on the server and this field decides which profile the list of
        // ADDONS comes from; the plugins one doesn't exist here. Report from Mane155 who caught
        // this: his profile 2 showed "0 addons" on native and 3 on the web app.
        // With uses_primary_addons=true and uses_primary_plugins=false, the web
        // resolved to profile 1 (and found the 3) while native asked for
        // profile 2, which has no row at all in the `addons` table — an
        // empty response, no error, and the settings screen saying zero.
        // The old name stays as a fallback: a row saved by a version that only
        // knew that column keeps being read.
        tmp[novos].usaAddonsDoPrimario =
          js_bruto(p, f, "uses_primary_addons", b, sizeof b)
          ? (strcmp(b, "true") == 0)
          : (js_bruto(p, f, "uses_primary_plugins", b, sizeof b)
             ? (strcmp(b, "true") == 0) : 0); }
      { char b[16];
        tmp[novos].usaPluginsDoPrimario =
          js_bruto(p, f, "uses_primary_plugins", b, sizeof b) &&
          !strcmp(b, "true"); }
      novos++;
    }
    if (novos > 0) { memcpy(lista, tmp, sizeof lista); n = novos; }
  }
  free(r);

  // Locks: a profile with a PIN can't be opened just by being on the list.
  r = sessao_rpc("sync_pull_profile_locks", "{}", &st);
  if (r && st >= 200 && st < 300) {
    for (p = js_raiz_array(r); p; p = js_prox(js_fim(p))) {
      const char *f = js_fim(p);
      int idx = (int)js_num(p, f, "profile_id", 0);
      char b[16];
      int i, travado;
      if (!idx) idx = (int)js_num(p, f, "profile_index", 0);
      // MEASURED: this RPC returns ONE ROW PER PROFILE, with `pin_enabled` false
      // when there is no PIN — it's not a list of only the locked ones. Marking every profile
      // that appears here locked ALL of them, and since none has a PIN no
      // typing would be accepted: nobody would get into their own account.
      travado = js_bruto(p, f, "pin_enabled", b, sizeof b)
                ? (strcmp(b, "true") == 0) : 0;
      for (i = 0; i < n; i++)
        if (lista[i].indice == idx) lista[i].temPin = travado;
    }
  }
  free(r);

  gravarCache();
  printf("[perfis] %d perfil(is), dono=%s, ativo=%d\n", n, dono, ativo);
  return n;
}

int           perfis_n(void)         { return n; }
const ContaPerfil *perfis_item(int i)     { return (i >= 0 && i < n) ? &lista[i] : NULL; }

const ContaPerfil *perfis_item_ativo(void) {
  int i;
  for (i = 0; i < n; i++) if (lista[i].indice == ativo) return &lista[i];
  return NULL;
}
const char   *perfis_dono(void)      { return dono; }
int           perfis_ativo(void)     { return ativo > 0 ? ativo : 1; }

// Addons are NOT per profile when the profile says it inherits the primary's.
//
// MEASURED in the web app (js/data/local/pluginStore.js:26):
//   return profile?.usesPrimaryPlugins && normalized !== "1" ? "1" : normalized;
// Native ignored this and always asked for profile_id=<index>, so a profile
// with the flag came back with ZERO addons — the report "profiles don't sync
// addons". Profile 1 is never redirected: it IS the origin.
int perfis_ativo_addons(void) {
  const ContaPerfil *p = perfis_item_ativo();
  int a = perfis_ativo();
  return (p && p->usaAddonsDoPrimario && a != 1) ? 1 : a;
}

int perfis_ativo_plugins(void) {
  const ContaPerfil *p = perfis_item_ativo();
  int a = perfis_ativo();
  return (p && p->usaPluginsDoPrimario && a != 1) ? 1 : a;
}

void perfis_carregar_ativo(void) {
  char *b = dados_ler(ARQ_ATIVO);
  if (b) {
    int v = atoi(b);
    // `gravado`, and NOT `escolhido`: reading the file proves that someone chose
    // yesterday, not that whoever is in front of the TV now is the same person.
    if (v > 0) { ativo = v; gravado = 1; }
    free(b);
  }
  // The row choice follows the profile from startup, otherwise profile 1's home
  // is built with profile 2's file until the first switch.
  fil_definir_perfil(ativo);
  // THE REMEMBERED SOURCE FOLLOWS THE PROFILE from startup, for the same reason as the
  // rows: without this, profile 2 would resume on the dubbed source that profile 1
  // chose, until the first switch.
  fontepref_definir_perfil(ativo);
  arteesc_definir_perfil(ativo);
  lerCache();
}

void perfis_definir_ativo(int indice) {
  char linha[32];
  if (indice <= 0) return;
  ativo = indice;
  fil_definir_perfil(indice);
  fontepref_definir_perfil(indice);
  arteesc_definir_perfil(indice);
  escolhido = 1;
  gravado = 1;
  snprintf(linha, sizeof linha, "%d\n", indice);
  dados_gravar(ARQ_ATIVO, linha);
  printf("[perfis] perfil ativo: %d\n", indice);
}

void perfis_manter_ativo(void) { escolhido = 1; }

int perfis_sem_escolha(void) {
  if (n <= 0) return 1;
  if (n == 1) return !lista[0].temPin;
  return 0;
}

int perfis_precisa_escolher(void) {
  return !escolhido && !perfis_sem_escolha();
}

int perfis_pode_dispensar(void) {
  const ContaPerfil *p;
  if (escolhido) return 1;
  if (!gravado) return 0;
  p = perfis_item_ativo();
  // Without the profile on the list there is no way to know if it is locked; refusing is the
  // safe answer. With it, Back only counts when there is no PIN — otherwise the
  // back key would be the lock's key.
  return p && !p->temPin;
}

int perfis_indice_sugerido(void) {
  int i;
  for (i = 0; i < n; i++) if (lista[i].indice == ativo) return i;
  return 0;
}

PerfilAcao perfis_acao(int i) {
  if (i < 0 || i >= n) return PERFIL_ACAO_NADA;
  return lista[i].temPin ? PERFIL_ACAO_PIN : PERFIL_ACAO_ENTRAR;
}

int perfis_verificar_pin(int indice, const char *pin) {
  Jsw w;
  char *r;
  int st = 0, ok = 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_ci(&w, "p_profile_id", indice);
  jsw_cs(&w, "p_pin", pin ? pin : "");
  jsw_obj_fim(&w);
  r = sessao_rpc("verify_profile_pin", jsw_texto_final(&w), &st);
  jsw_livre(&w);
  // THREE answers and not two. "I couldn't ask" is not "you got it wrong": with
  // two values, a TV without network accused the person of getting the PIN wrong that they
  // typed correctly — and the screen even had the connection warning, just unreachable.
  if (!r || st < 200 || st >= 300) { free(r); return -1; }
  // The RPC returns a boolean; accepting only HTTP 200 would let a wrong PIN
  // through, which answers 200 with `false`.
  ok = (strstr(r, "true") != NULL);
  free(r);
  return ok;
}

void perfis_esquecer(void) {
  memset(lista, 0, sizeof lista);
  n = 0;
  dono[0] = 0;
  ativo = 1;
  escolhido = 0;
  gravado = 0;
  dados_apagar(ARQ_ATIVO);
  // The LIST cache goes with it. It holds the names of the previous account's people
  // and their avatar URLs — leaving it on the device would make the next account's
  // choice screen open showing the previous account's family.
  dados_apagar(ARQ_LISTA);
  printf("[perfis] perfis esquecidos (saiu da conta)\n");
}
