#include "addons.h"
#include "subtitle_catalog.h"
#include "lang.h"
#include "langs.h"
#include "streams.h"
#include "debrid.h"
#include "net.h"
#include "js.h"
#include "milestone.h"
#include "source_cache.h"
#include "plugins.h"
// So para a cache UNICA de manifesto (desc_manifest_cache_get/guardar): ver
// a nota grande em probe(), mais abaixo.
#include "discovery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>

// O limite e o mesmo do sync. Com 16, a conta de 18 addons cortava justamente
// a instancia Xperience usada pelas colecoes no fim da lista: a pasta aparecia,
// mas dizia que o addon nao estava instalado. O limite comum fica no header.
#define ADD_MAX ADD_LIST_MAX

// `fonte` marca quem realmente entrega stream. Descoberto pelo manifesto: o
// Xperience declara resources catalog/meta/subtitles e NENHUM stream, entao
// respondia {"streams":[]} para tudo. Consultar quem nao fornece e um
// round-trip jogado fora em CADA abertura de titulo.
// `ativo` existe porque a lista precisa MOSTRAR o que esta desligado. Antes, um
// addon desligado na conta era descartado na leitura, entao nao havia como
// ve-lo nem religa-lo pela TV — so pelo celular.
// `sondado` diz se as capacidades vieram do MANIFESTO ou sao a suposicao
// inicial. A diferenca importa na tela: "ainda nao sei" e diferente de "nao
// fornece".
static struct {
  char name_str[64], nameBase[64]; char base[ADD_URL_MAX];
  // Alguns addons configuram a instancia pela query do manifesto. Ela deve
  // acompanhar /stream e /subtitles, depois do caminho do recurso.
  char query[ADD_URL_MAX];
  int source2, catalog, subtitle, meta;
  int active, probed;
  char id[96];   // "id" do manifesto; as colecoes da conta apontam para ele
  // Catalogos de canal do manifesto (ver addons_catalogs_channel). `channelRead`
  // separa "nao declara nenhum" de "manifesto ainda nao lido".
  AddCatChannel channel[ADD_CHANNEL_MAX]; int nChannel, channelRead;
} addon[ADD_MAX];
static int nAddon;
static unsigned versionList;   // ver addons_version

// Duas instalacoes configuradas do mesmo addon podem ter o mesmo nome no
// manifesto, mas URLs e fontes diferentes. O nome que acompanha cada Stream
// precisa ser unico; a folha de fontes usa esse nome como chave dos filtros.
static void updateNames(void) {
  for (int i = 0; i < nAddon; i++) {
    const char *base = addon[i].nameBase[0] ? addon[i].nameBase : "Addon";
    int total = 0, order = 0;
    for (int j = 0; j < nAddon; j++)
      if (!strcmp(addon[j].nameBase, base)) {
        total++;
        if (j <= i) order++;
      }
    if (total > 1)
      snprintf(addon[i].name_str, sizeof addon[i].name_str, "%.56s (%d)", base, order);
    else snprintf(addon[i].name_str, sizeof addon[i].name_str, "%s", base);
  }
}
static _Atomic AddState state = ADD_STOPPED;
static pthread_t thread;
static char targetId[64], targetKind[16];
const char *addons_kind_target(void) { return targetKind; }
// BASE DO ADDON QUE PUBLICOU O ALVO, quando se sabe (canal vindo do guia).
// Com ela, a consulta vai SO a esse addon. Vazia = todos, como sempre foi.
//
// POR QUE: um canal do "Meu Futebol" perguntava fonte ao FrostView, ao
// Debridio, ao AIOStreams — e o FrostView, fora do ar com 408 o dia inteiro,
// segurava a resposta ate o timeout dele. MEDIDO na C9 em 18/09, dono no
// controle: FrostView ligado, dezenas de segundos e cartao de erro; desligado,
// 1,6 s da tecla ate a fonte. O canal nunca foi dele. Nao ha motivo para
// perguntar a quem nao publicou o canal — o id do canal e do addon que o
// declarou, e outro addon nao o conhece (o Meu Futebol responde 404 a id
// alheio, ja se mediu hoje).
static char targetBase[ADD_URL_MAX];
// A COPIA QUE O FIO LE. app.c chama addons_set_origin(NULL) logo depois de
// addons_fetch, e o fio so acorda depois disso: lendo targetBase direto ele
// achava a origem vazia e perguntava a TODOS os addons — MEDIDO na C9 em
// 18/09 (Debridio e AIOStreams consultados por canal do Meu Futebol com a
// origem definida). A busca copia no disparo; o que o app zere depois nao
// importa mais.
static char threadBase[ADD_URL_MAX];
static int threadLive;
static Stream *result;
static int nResult;
static Stream *partialResult;
static int nPartial;
static _Atomic int partialReady;
static char pendId[64], pendKind[16];
// O alvo corrente esta sendo buscado pelo PREFETCH do guia (source_cache.c), e
// nao por `fio`: addons_fetch o encontrou a caminho e resolveu esperar em vez
// de repetir. addons_state e quem colhe. Ver addons_fetch.
static int adopted;
static void fireSearch(void);

// A BASE de um addon a partir da URL guardada (arquivo local ou conta). A URL
// aponta para o manifesto; a base e ela sem o sufixo, e e dela que saem
// <base>/catalog/..., <base>/stream/... e <base>/manifest.json.
//
// A REGRA E UMA SO, E MORA AQUI. Havia tres copias dela (arquivo local, conta
// e a comparacao "a lista mudou?") e as tres tinham o mesmo furo: so
// reconheciam "/manifest.json" no FIM EXATO da string. O Bingecat entrega a
// URL como .../manifest.json?ver=N — com query string — e o sufixo nao casava.
// A "base" ficava sendo a URL inteira, e TODO pedido virava
// .../manifest.json?ver=N/catalog/movie/<id>.json. O servidor dele responde a
// isso com o proprio manifesto (HTTP 200, corpo com "catalogs" e sem "metas"),
// entao readCatalog via "respondeu, zero itens" e o log dizia "catalogo vazio"
// para os 21 catalogos, inclusive "Because you watched Silo" — um catalogo que,
// pedido pela base certa, devolve 12 titulos. E a issue #24 inteira: nao era
// falta de parametro, era a URL.
//
// A base e separada da query para montar o caminho ANTES dos parametros.
// Alguns addons configuram a instancia pela query; descartá-la fazia as
// consultas de fontes e legendas atingirem outra configuracao.
static void baseNormalized(const char *url, char *dst, size_t size) {
  size_t k;
  char *q;
  snprintf(dst, size, "%s", url);
  q = strchr(dst, '?');
  if (q) *q = 0;
  k = strlen(dst);
  if (k > 14 && !strcmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  // Barra final fora nos dois casos: "<base>//catalog" e uma URL diferente de
  // "<base>/catalog" para mais de um servidor.
  while (k && dst[k - 1] == '/') dst[--k] = 0;
}

static void queryDaUrl(const char *url, char *dst, size_t size) {
  const char *q = url ? strchr(url, '?') : NULL;
  snprintf(dst, size, "%s", q ? q : "");
}

int addons_build_url(int i, const char *resource, char *dst, size_t size) {
  int n;
  if (!dst || !size || i < 0 || i >= nAddon || !resource || resource[0] != '/')
    return 0;
  n = snprintf(dst, size, "%s%s%s", addon[i].base, resource, addon[i].query);
  if (n < 0 || (size_t)n >= size) { dst[0] = 0; return 0; }
  return 1;
}

// --- leitura do arquivo de configuracao -------------------------------------

// Perfil cuja conta mandou a lista atual; 0 = pacote ou nada. Ver addons.h.
static int profileList;
void addons_mark_da_account(int profile) { profileList = profile > 0 ? profile : 0; }
int  addons_profile_da_list(void) { return profileList; }

int addons_load(const char *dirArt) {
  char path_str[600], line[ADD_URL_MAX + 256];
  FILE *f;
  profileList = 0;
  snprintf(path_str, sizeof path_str, "%s/addons.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) { printf("[addons] no %s\n", path_str); return 0; }
  nAddon = 0;
  while (nAddon < ADD_MAX && fgets(line, sizeof line, f)) {
    char *tab = strchr(line, '\t');
    char *end_pos;
    // TAB e nao "|" como separador: nome de addon contem "|" de verdade
    // ("AIOStreams | ElfHosted") e partir no primeiro pipe corrompia a URL.
    if (!tab) continue;
    *tab = 0;
    end_pos = tab + 1 + strlen(tab + 1);
    while (end_pos > tab + 1 && (end_pos[-1] == '\n' || end_pos[-1] == '\r' || end_pos[-1] == ' ')) *--end_pos = 0;
    if (line[0] == '#' || !tab[1]) continue;
    // Terceira coluna (opcional): 1 = fornece stream. Ausente vale 1, para
    // arquivo antigo continuar funcionando.
    addon[nAddon].source2 = 1;
    addon[nAddon].catalog = 1;
    addon[nAddon].subtitle = 0;
    addon[nAddon].meta = 1;
    { char *tab2 = strchr(tab + 1, '\t');
      if (tab2) {
        char *tab3;
        *tab2 = 0;
        tab3 = strchr(tab2 + 1, '\t');
        if (tab3) {
          char *tab4 = strchr(tab3 + 1, '\t');
          *tab3 = 0;
          if (tab4) { *tab4 = 0; addon[nAddon].subtitle = atoi(tab4 + 1); }
          addon[nAddon].catalog = atoi(tab3 + 1);
        }
        addon[nAddon].source2 = atoi(tab2 + 1);
      } }
    // LIGADO. O arquivo nao tem coluna de ligado/desligado — quem o escreve
    // esta dizendo "use estes". Faltava esta linha, e a entrada nascia com
    // ativo=0 (o vetor e estatico, nasce zerado): addons_query exige
    // `ativo && fonte`, entao NENHUM addon do arquivo era consultado por
    // fonte, por legenda (laco de fetchSubtitles) nem por catalogo
    // (addons_has_catalog) — apareciam na lista e nao serviam para nada. So
    // nao deu relato porque a lista da conta chega logo depois e substitui a
    // do arquivo em quase todo aparelho; quem nao tem conta ficava sem nada.
    addon[nAddon].active = 1;
    snprintf(addon[nAddon].nameBase, sizeof addon[nAddon].nameBase, "%s", line);
    baseNormalized(tab + 1, addon[nAddon].base, sizeof addon[nAddon].base);
    queryDaUrl(tab + 1, addon[nAddon].query, sizeof addon[nAddon].query);
    nAddon++;
  }
  fclose(f);
  updateNames();
  { int f = 0, k;
    for (k = 0; k < nAddon; k++) f += addon[k].source2;
    printf("[addons] %d configured, %d provide streams\n", nAddon, f); }
  return nAddon;
}

// A lista que chegou e IGUAL a que ja esta valendo?
//
// Sem esta pergunta, `remontar` era ligado a cada ciclo de sync so porque a
// resposta chegou — e a resposta chega a cada cinco minutos, identica. O
// resultado era um ciclo de descoberta completo (Trakt, todos os manifestos,
// todos os catalogos) a cada cinco minutos, para sempre, e a home reassentando
// junto. Tambem e ele que republica o catalogo por baixo de quem esta parado
// numa pagina de titulo.
static int listSame(const AddonRemote *new2, int n) {
  int i, k = 0;
  for (i = 0; i < n && k < ADD_MAX; i++) {
    char base[ADD_URL_MAX];
    if (!new2[i].url[0]) continue;
    baseNormalized(new2[i].url, base, sizeof base);
    if (k >= nAddon) return 0;
    if (strcmp(addon[k].base, base)) return 0;
    { char query[ADD_URL_MAX];
      queryDaUrl(new2[i].url, query, sizeof query);
      if (strcmp(addon[k].query, query)) return 0; }
    if (addon[k].active != (new2[i].active ? 1 : 0)) return 0;
    k++;
  }
  return k == nAddon;
}

int addons_set_list(const AddonRemote *new2, int n) {
  int i, accepted = 0;
  if (!new2 || n <= 0) {
    // Vazio nao substitui. Ver o comentario no cabecalho: uma resposta vazia
    // nao se distingue de uma delecao, e a diferenca entre as duas e a pessoa
    // ficar ou nao sem nenhuma fonte.
    printf("[addons] account list came empty; keeping the local one (%d)\n", nAddon);
    return 0;
  }
  // NADA MUDOU: nao substitui e diz que nao mudou. Substituir seria pior do que
  // inutil — o laco abaixo zera `sondado` e o `id` do manifesto, entao reaplicar
  // uma lista identica jogaria fora o que a sonda aprendeu e faria as colecoes
  // da conta perderem a URL dos addons ate a proxima leitura.
  if (listSame(new2, n)) return 0;
  for (i = 0; i < n && accepted < ADD_MAX; i++) {
    // Addon DESLIGADO tambem entra: ele aparece na lista e pode ser religado
    // aqui. So nao e consultado (ver ativoParaConsulta).
    if (!new2[i].url[0]) continue;
    // ZERAR A ENTRADA INTEIRA, e nao so os campos que a conta traz.
    //
    // `id` (o do manifesto) so e preenchido pela sonda, e este laco nunca o
    // tocava: numa segunda chamada — e ela acontece a cada ciclo de sync — o
    // slot herdava o id do addon que estava ANTES naquela posicao, agora com
    // uma base diferente. addons_base_by_id passava a devolver a base ERRADA
    // para aquele id, e quem consulta esse mapa sao as fontes das colecoes da
    // conta (collections.c): a pasta abria o catalogo de outro addon, ou nenhum.
    memset(&addon[accepted], 0, sizeof addon[accepted]);
    snprintf(addon[accepted].nameBase, sizeof addon[accepted].nameBase, "%s",
             new2[i].name_str[0] ? new2[i].name_str : "Addon");
    baseNormalized(new2[i].url, addon[accepted].base, sizeof addon[accepted].base);
    queryDaUrl(new2[i].url, addon[accepted].query, sizeof addon[accepted].query);
    // A conta nao diz o que cada addon fornece; o manifesto e que diria, e
    // consultar todos no arranque custaria uma viagem por addon. Assumir que
    // fornece tudo faz no maximo uma consulta vazia a mais por titulo — o
    // contrario (assumir que nao fornece) esconderia fontes de verdade.
    // Ate o manifesto responder, assume-se que fornece tudo — inclusive
    // LEGENDA, que antes ficava em 0 e contradizia o comentario acima. O
    // efeito de legenda=0 era pior do que uma consulta a mais: fetchSubtitles
    // pula quem nao declara legenda, entao numa conta sincronizada o
    // OpenSubtitles nunca era consultado e nao havia legenda nenhuma.
    addon[accepted].source2 = 1;
    addon[accepted].catalog = 1;
    addon[accepted].subtitle = 1;
    addon[accepted].meta = 1;
    addon[accepted].probed = 0;
    addon[accepted].channelRead = 0; addon[accepted].nChannel = 0;
    addon[accepted].active = new2[i].active ? 1 : 0;
    accepted++;
  }
  if (accepted == 0) {
    printf("[addons] account came without usable addons; keeping the local list\n");
    return 0;
  }
  nAddon = accepted;
  updateNames();
  printf("[addons] %d from the account\n", nAddon);
  // DIZER QUANDO CORTOU. Um addon que some sem uma linha de log e indistinguivel
  // de um addon que a conta nao tem.
  { int useful = 0, q;
    for (q = 0; q < n; q++) if (new2[q].url[0]) useful++;
    if (useful > accepted)
      printf("[addons] %d from the account left out: the app keeps at most %d\n",
             useful - accepted, ADD_MAX); }
  versionList++;
  return 1;
}

int addons_export(AddonRemote *out2, int max) {
  int i, k = 0;
  for (i = 0; i < nAddon && k < max; i++) {
    // O sufixo "(1)/(2)" e so da interface; nao regravar esse nome gerado na
    // conta, senao a proxima sincronizacao acumula apelidos artificiais.
    snprintf(out2[k].name_str, sizeof out2[k].name_str, "%s", addon[i].nameBase);
    // A conta guarda a URL do manifesto. Exportar apenas a base removia esse
    // sufixo e podia sobrescrever uma configuracao valida no proximo sync.
    if (snprintf(out2[k].url, sizeof out2[k].url, "%s/manifest.json%s",
                 addon[i].base, addon[i].query) >= (int)sizeof out2[k].url)
      continue;
    out2[k].active = addon[i].active;
    k++;
  }
  return k;
}

void addons_forget(void) {
  memset(addon, 0, sizeof addon);
  nAddon = 0;
  profileList = 0;
  versionList++;
  printf("[addons] list forgotten (left the account)\n");
}

int addons_n(void) { return nAddon; }
// Sobe a cada mudanca na LISTA (conta, liga/desliga, adicao, esquecer). Quem
// ja consultou fontes com a lista antiga refaz a consulta ao ver mudar.
unsigned addons_version(void) { return versionList; }

// O id do manifesto ("com.frostview"), ou "" enquanto a sonda nao o leu. E o
// prefixo da homeCatalogKey dos catalogos deste addon — e por isso a poda de
// fantasmas de rows.c pede por ele.
const char *addons_id_manifest(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].id : "";
}
// Nome de exibicao pelo id do manifesto; "" quando nenhum addon da lista tem
// esse id (addon removido, ou sonda ainda nao leu o manifesto).
const char *addons_name_by_id(const char *id) {
  int i;
  if (!id || !id[0]) return "";
  for (i = 0; i < nAddon; i++) if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].name_str;
  return "";
}

const char *addons_base(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].base : "";
}

// Quarta coluna de addons.txt. Como a de stream, ausente vale 1 — arquivo
// antigo continua funcionando, so faz uma consulta a mais que pode dar vazio.
int addons_has_catalog(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].active && addon[i].catalog) : 0;
}
int addons_has_meta(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].active && addon[i].meta) : 0;
}
AddState addons_state(void) {
  AddState e = atomic_load(&state);
  // Os addons HTTP ja responderam, mas plugins JS ainda podem estar lendo
  // provedores. Mostrar as fontes diretas agora e liberar o play automatico.
  if (atomic_exchange(&partialReady, 0)) {
    if (!pendId[0]) stream_set_list(partialResult, nPartial);
    free(partialResult);
    partialResult = NULL;
    nPartial = 0;
  }
  // Publica no fio da UI: nenhum desenho observa uma lista parcialmente escrita.
  if (threadLive && e != ADD_FETCHING) {
    pthread_join(thread, NULL);
    threadLive = 0;
    if (!pendId[0]) stream_set_list(result, nResult);
    free(result); result = NULL; nResult = 0;
    if (pendId[0]) {
      char id[64], kind[16];
      snprintf(id, sizeof id, "%s", pendId);
      snprintf(kind, sizeof kind, "%s", pendKind);
      pendId[0] = 0;
      addons_fetch(id, kind);
      return ADD_FETCHING;
    }
    e = atomic_load(&state);
  }
  // O alvo esta a caminho pelo prefetch: colhe quando chegar. Se o prefetch
  // cedeu ou nao trouxe nada, a busca real sai daqui — o pedido nunca fica
  // pendurado em "buscando" por causa de um atalho que nao deu certo.
  if (adopted && !threadLive) {
    Stream *l; int n;
    int r = source_cache_take(targetId, targetKind, &l, &n);
    if (r == FC_HIT) {
      adopted = 0;
      printf("[addons] %s: %d sources from prefetch\n", targetId, n);
      stream_set_list(l, n);
      free(l);
      state = n ? ADD_READY : ADD_EMPTY;
      return atomic_load(&state);
    }
    if (r == FC_NOTHING) { adopted = 0; fireSearch(); }
    return ADD_FETCHING;
  }
  // Busca principal ociosa: e a vez do prefetch pendente, se houver.
  if (e != ADD_FETCHING && !threadLive) source_cache_advance();
  return e;
}

int addons_busy(void) {
  return threadLive || adopted || atomic_load(&state) == ADD_FETCHING;
}

// --- leitura tolerante de JSON ----------------------------------------------
// Um analisador completo nao se paga aqui: o formato e conhecido e raso, e o
// que importa e nunca travar com campo faltando. Cada funcao devolve o que
// achou ou nada, e quem chama decide.

static const char *skipsSpace(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

// Copia o valor textual de "chave" dentro do objeto que comeca em `obj`,
// respeitando escapes. Devolve 1 se achou.
static int fieldText(const char *obj, const char *endObj, const char *key2,
                      char *dst, size_t size) {
  char search[48];
  const char *p;
  size_t k = 0;
  snprintf(search, sizeof search, "\"%s\"", key2);
  p = strstr(obj, search);
  if (!p || p >= endObj) return 0;
  p = skipsSpace(p + strlen(search));
  if (*p != ':') return 0;
  p = skipsSpace(p + 1);
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < size) {
    if (*p == '\\' && p[1]) {
      p++;
      // \u..... vira "?" de proposito: os nomes vem cheios de emoji e o texto
      // e so para exibicao. Decodificar UTF-16 aqui seria trabalho sem retorno.
      if (*p == 'u') { p += 5; dst[k++] = ' '; continue; }
      if (*p == 'n' || *p == 't' || *p == 'r') { p++; dst[k++] = ' '; continue; }
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return k > 0;
}

// Acha o fim do objeto JSON que comeca em `p` (que aponta para '{').
static const char *endObject(const char *p) {
  int prof = 0, text = 0;
  for (; *p; p++) {
    if (text) { if (*p == '\\') p++; else if (*p == '"') text = 0; continue; }
    if (*p == '"') text = 1;
    else if (*p == '{') prof++;
    else if (*p == '}' && --prof == 0) return p + 1;
  }
  return p;
}

// --- legendas ---------------------------------------------------------------

static Subtitle legs[SUB_MAX];
static int nLegs;
static pthread_t threadSub;
static int threadSubLive, threadSubCreated, subStop;
static char subId[64], subKind[16], subFilename[512], subHash[64];
static uint64_t subSize;
static unsigned subGen, subVersion;
static pthread_mutex_t subLock = PTHREAD_MUTEX_INITIALIZER;
unsigned addons_subtitles_version(void) {pthread_mutex_lock(&subLock);unsigned v=subVersion;pthread_mutex_unlock(&subLock);return v;}

int addons_n_subtitles(void) {
  int n;
  pthread_mutex_lock(&subLock); n = nLegs; pthread_mutex_unlock(&subLock);
  return n;
}
int addons_subtitles_ready(void) {
  int r;
  pthread_mutex_lock(&subLock); r = !threadSubLive && subId[0]; pthread_mutex_unlock(&subLock);
  return r;
}
const Subtitle *addons_subtitle(int i) {
  const Subtitle *r = NULL;
  pthread_mutex_lock(&subLock);
  if (i >= 0 && i < nLegs) r = &legs[i];
  pthread_mutex_unlock(&subLock);
  return r;
}

static int requestChanged(unsigned gen) {
  int changed;
  pthread_mutex_lock(&subLock);
  changed = subStop || gen != subGen;
  pthread_mutex_unlock(&subLock);
  return changed;
}

static void episodeRequest(const char *id, int *season, int *episode2) {
  const char *p = strchr(id, ':');
  *season = *episode2 = 0;
  if (p) sscanf(p + 1, "%d:%d", season, episode2);
}

static void namesSubtitle(const char *obj, const char *end_pos,
                         char *file, size_t sizeFile,
                         char *release, size_t sizeRelease) {
  static const char *const names[] = {
    "subtitleFileName", "fileName", "filename", "name", "title"
  };
  static const char *const releases[] = {
    "movieReleaseName", "releaseName", "release"
  };
  file[0] = release[0] = 0;
  for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
    if (js_text(obj, end_pos, names[i], file, sizeFile)) break;
  for (size_t i = 0; i < sizeof releases / sizeof releases[0]; i++)
    if (js_text(obj, end_pos, releases[i], release, sizeRelease)) break;
  if (!file[0]) {
    char url[600];
    if (js_text(obj, end_pos, "url", url, sizeof url)) {
      const char *base = strrchr(url, '/');
      const char *ext;
      base = base ? base + 1 : url;
      ext = strrchr(base, '.');
      if (ext && (!strncasecmp(ext, ".srt", 4) || !strncasecmp(ext, ".ass", 4) ||
                  !strncasecmp(ext, ".ssa", 4) || !strncasecmp(ext, ".vtt", 4))) {
        size_t len = strcspn(base, "?#");
        if (len > 8 && len < sizeFile) {
          memcpy(file, base, len);
          file[len] = 0;
        }
      }
    }
  }
  if (!file[0] && release[0])
    snprintf(file, sizeFile, "%s", release);
}

static int episodeCorrect(const char *obj, const char *end_pos, int season, int episode2) {
  int t, e;
  if (season <= 0 || episode2 <= 0) return 1;
  t = (int)js_num(obj, end_pos, "season", -1);
  e = (int)js_num(obj, end_pos, "episode", -1);
  // Alguns addons antigos nao devolvem os campos. Quando devolvem, eles sao
  // uma garantia: nunca mostre T2E3 numa busca por T2E4.
  if ((t >= 0 && t != season) || (e >= 0 && e != episode2)) return 0;
  if (t >= 0 || e >= 0) return 1;
  // Alguns addons omitem season/episode mas devolvem o episodio no nome do
  // arquivo. Antes aceitavamos S02E03 numa busca por T2E4 e depois fabricavamos
  // o rotulo T2E4 com base no pedido, escondendo o erro. Se o nome traz uma
  // identidade verificavel, ela precisa casar; nome sem marcador segue aceito.
  { char names[2][256], low[256]; size_t i;
    namesSubtitle(obj, end_pos, names[0], sizeof names[0], names[1], sizeof names[1]);
    for (int k = 0; k < 2; k++) {
      for (i = 0; names[k][i] && i + 1 < sizeof low; i++)
        low[i] = (char)tolower((unsigned char)names[k][i]);
      low[i] = 0;
      for (i = 0; low[i]; i++) {
        int nt = -1, ne = -1;
        if (sscanf(low + i, "s%2de%2d", &nt, &ne) == 2 ||
            sscanf(low + i, "%2dx%2d", &nt, &ne) == 2)
          if (nt != season || ne != episode2) return 0;
      }
    }
  }
  return 1;
}

#define SUB_THREADS 4
#define SUB_BY_ADDON SUB_MAX
typedef struct {
  char id[64], kind[16], filename[512], hash[64];
  uint64_t size;
  unsigned gen;
  int indices[ADD_MAX], n, next;
  char *bodies[ADD_MAX];
  pthread_mutex_t lock;
} QuerySub;

static void *threadSubtitlesAddon(void *u) {
  QuerySub *c = u;
  for (;;) {
    int order, i;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&c->lock);
    order = c->next++;
    pthread_mutex_unlock(&c->lock);
    if (order >= c->n || requestChanged(c->gen)) return NULL;
    i = c->indices[order];
    { char resource[2048], extra[1792]="", encoded[1536];size_t used=0;
      if(c->hash[0]) {subtitle_url_encode(c->hash,encoded,sizeof encoded);used+=snprintf(extra+used,sizeof extra-used,"videoHash=%s",encoded);}
      if(c->size)used+=snprintf(extra+used,sizeof extra-used,"%svideoSize=%llu",used?"&":"",(unsigned long long)c->size);
      if(c->filename[0]) {subtitle_url_encode(c->filename,encoded,sizeof encoded);snprintf(extra+used,sizeof extra-used,"%sfilename=%s",used?"&":"",encoded);}
      snprintf(resource, sizeof resource, "/subtitles/%s/%s%s%s.json", c->kind, c->id,extra[0]?"/":"",extra);
      if (!addons_build_url(i, resource, url, sizeof url)) continue; }
    c->bodies[order] = net_download(url, 20);
  }
}

static void *fetchSubtitles(void *u) {
  (void)u;
  for (;;) {
    Subtitle *found = calloc(SUB_MAX, sizeof *found);
    Subtitle *byAddon[ADD_MAX] = {0};
    int count[ADD_MAX] = {0};
    QuerySub c = {0};
    char id[64], kind[16];
    unsigned gen;
    int nFound = 0, season, episode2, i, k;

    if (!found) {
      pthread_mutex_lock(&subLock);
      threadSubLive = 0;
      pthread_mutex_unlock(&subLock);
      return NULL;
    }

    pthread_mutex_lock(&subLock);
    if (subStop) { threadSubLive = 0; pthread_mutex_unlock(&subLock); free(found); return NULL; }
    snprintf(id, sizeof id, "%s", subId);
    snprintf(kind, sizeof kind, "%s", subKind);
    gen = subGen;
    snprintf(c.filename,sizeof c.filename,"%s",subFilename);
    snprintf(c.hash,sizeof c.hash,"%s",subHash);c.size=subSize;
    pthread_mutex_unlock(&subLock);
    episodeRequest(id, &season, &episode2);

    snprintf(c.id, sizeof c.id, "%s", id);
    snprintf(c.kind, sizeof c.kind, "%s", kind);
    c.gen = gen;
    for (i = 0; i < nAddon; i++)
      if (addon[i].active && addon[i].subtitle) c.indices[c.n++] = i;
    pthread_mutex_init(&c.lock, NULL);
    if (c.n) {
      pthread_t threads[SUB_THREADS];
      int made_ones = 0;
      for (i = 0; i < c.n && i < SUB_THREADS; i++)
        if (pthread_create(&threads[made_ones], NULL, threadSubtitlesAddon, &c) == 0) made_ones++;
      if (!made_ones) threadSubtitlesAddon(&c);
      for (i = 0; i < made_ones; i++) pthread_join(threads[i], NULL);
    }
    pthread_mutex_destroy(&c.lock);

    if (!requestChanged(gen)) for (i = 0; i < c.n; i++) {
      const char *p = c.bodies[i] ? js_array(c.bodies[i], NULL, "subtitles") : NULL;
      if (!p) continue;
      int capacity=0;
      for(const char *q=p;q && capacity<SUB_BY_ADDON;q=js_next(js_end(q)))capacity++;
      byAddon[i] = calloc(capacity?capacity:1,sizeof(Subtitle));
      if (!byAddon[i]) continue;
      for(const char *q=p;q && count[i]<capacity;q=js_next(js_end(q))) {
        const char *f=js_end(q);Subtitle *d=&byAddon[i][count[i]];
        char raw[256]="";memset(d,0,sizeof *d);
        if(!episodeCorrect(q,f,season,episode2) ||
           !js_text_root_em(q,f,"url",d->url,sizeof d->url) || !d->url[0] || strlen(d->url)>=sizeof d->url-1)continue;
        js_text_root_em(q,f,"id",d->id,sizeof d->id);
        js_text_root_em(q,f,"lang",raw,sizeof raw);
        if(!raw[0])js_text_root_em(q,f,"language",raw,sizeof raw);
        subtitle_language(raw,d->id,d->lang,sizeof d->lang);
        if(!d->id[0]) { uint32_t hash=0;for(const unsigned char *u=(const unsigned char *)d->url;*u;u++)hash=hash*31+*u;
          int64_t signedHash=(int32_t)hash;snprintf(d->id,sizeof d->id,"%s-%lld",raw[0]?raw:"unk",(long long)(signedHash<0?-signedHash:signedHash)); }
        subtitle_headers(q,f,d->headers,sizeof d->headers);
        namesSubtitle(q,f,d->file,sizeof d->file,d->release,sizeof d->release);
        if(!d->file[0] && strchr(d->id,'.'))snprintf(d->file,sizeof d->file,"%s",d->id);
        d->fps=js_num(q,f,"fps",0);
        if(d->fps<=0)d->fps=js_num(q,f,"frameRate",0);
        if(d->fps<=0)d->fps=js_num(q,f,"fpsMilli",0)/1000.0;
        if(d->fps<15 || d->fps>120)d->fps=0;
        snprintf(d->provider,sizeof d->provider,"%s",addon[c.indices[i]].name_str);
        snprintf(d->label2,sizeof d->label2,"%s",lang_name(d->lang));
        int duplicate=0;
        for(int j=0;j<count[i];j++)if(!strcmp(d->url,byAddon[i][j].url) && !strcasecmp(d->lang,byAddon[i][j].lang)){duplicate=1;break;}
        if(!duplicate)count[i]++;
      }
      printf("[subtitles] %s: %d result(s)\n", addon[c.indices[i]].name_str, count[i]);
    }
    // The Enhanced merges by addon order; the menu sorts each language by ID.
    for(i=0;i<c.n && nFound<SUB_MAX;i++)
      for(k=0;k<count[i] && nFound<SUB_MAX;k++)found[nFound++]=byAddon[i][k];
    for (i = 0; i < c.n; i++) { free(byAddon[i]); free(c.bodies[i]); }

    pthread_mutex_lock(&subLock);
    if (subStop) { threadSubLive = 0; pthread_mutex_unlock(&subLock); free(found); return NULL; }
    if (gen != subGen) { pthread_mutex_unlock(&subLock); free(found); continue; }
    memcpy(legs, found, (size_t)nFound * sizeof *found);
    nLegs = nFound;subVersion++;
    threadSubLive = 0;
    pthread_mutex_unlock(&subLock);
    free(found);
    printf("[subtitles] %s: %d\n", id, nFound);
    fflush(stdout);
    return NULL;
  }
}


// ------------------------------------------------------------ lista e sonda

int addons_active(int i)   { return (i >= 0 && i < nAddon) ? addon[i].active : 0; }
int addons_probed(int i) { return (i >= 0 && i < nAddon) ? addon[i].probed : 0; }
int addons_catalogs_channel(int i, AddCatChannel *out2, int max) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].channelRead) return -1;
  for (k = 0; k < addon[i].nChannel && k < max; k++) out2[k] = addon[i].channel[k];
  return k;
}
const char *addons_name(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].name_str : "";
}
int addons_provides(int i, int what) {
  if (i < 0 || i >= nAddon) return 0;
  if (what == ADD_CATALOG) return addon[i].catalog;
  if (what == ADD_STREAM)   return addon[i].source2;
  return addon[i].subtitle;
}
int addons_toggle(int i) {
  if (i < 0 || i >= nAddon) return 0;
  addon[i].active = !addon[i].active;
  versionList++;
  printf("[addons] %s: %s\n", addon[i].name_str, addon[i].active ? "on" : "off");
  fflush(stdout);
  return addon[i].active;
}

// ACRESCENTA UM ADDON, sem passar por addons_set_list.
//
// POR QUE NAO REUSAR addons_set_list: ela REFAZ a lista inteira, e com
// isso zera `sondado` e o `id` de manifesto de TODOS os addons — inclusive dos
// que ja estavam sondados e nada tinham a ver com a instalacao. O id do
// manifesto e a chave que as colecoes da conta usam (addons_base_by_id), entao
// perde-lo faz colecao abrir vazia ate a proxima sonda. Ela tambem registra
// "[addons] N vindos da conta", que seria mentira para uma lista que veio do
// guia.
//
// Capacidades nascem SUPOSTAS como no carregador do arquivo (fonte e catalogo
// sim, legenda nao) e `sondado` em 0: a sonda do manifesto corrige depois, e
// ate la o custo de supor e uma consulta vazia.
//
// Devolve 1 se entrou, 0 se a lista esta cheia ou o addon ja existe. Comparacao
// por base NORMALIZADA, e nao pela URL crua: "<base>", "<base>/" e
// "<base>/manifest.json" sao o mesmo addon.
int addons_add(const char *name_str, const char *urlManifest) {
  char new2[ADD_URL_MAX], query[ADD_URL_MAX];
  int i;
  if (!urlManifest || !*urlManifest) return 0;
  if (nAddon >= ADD_MAX) {
    printf("[addons] didn't fit: the list already has %d\n", ADD_MAX);
    fflush(stdout);
    return 0;
  }
  baseNormalized(urlManifest, new2, sizeof new2);
  queryDaUrl(urlManifest, query, sizeof query);
  if (!new2[0]) return 0;
  for (i = 0; i < nAddon; i++) {
    char base[ADD_URL_MAX];
    baseNormalized(addon[i].base, base, sizeof base);
    if (!strcmp(base, new2) && !strcmp(addon[i].query, query)) {
      printf("[addons] already installed: %s\n", addon[i].name_str);
      fflush(stdout);
      return 0;
    }
  }
  memset(&addon[nAddon], 0, sizeof addon[nAddon]);
  snprintf(addon[nAddon].nameBase, sizeof addon[nAddon].nameBase, "%s",
           name_str && *name_str ? name_str : new2);
  snprintf(addon[nAddon].base, sizeof addon[nAddon].base, "%s", new2);
  snprintf(addon[nAddon].query, sizeof addon[nAddon].query, "%s", query);
  addon[nAddon].source2 = 1;
  addon[nAddon].catalog = 1;
  addon[nAddon].meta = 1;
  addon[nAddon].subtitle = 0;
  addon[nAddon].active = 1;
  addon[nAddon].probed = 0;
  addon[nAddon].channelRead = 0; addon[nAddon].nChannel = 0;
  nAddon++;
  updateNames();
  versionList++;
  printf("[addons] installed by the guide: %s (%s)\n",
         addon[nAddon - 1].name_str, new2);
  fflush(stdout);
  return 1;
}

// SONDA DO MANIFESTO. Ate ela responder, o app assume que todo addon fornece
// tudo — e essa suposicao custa no maximo uma consulta vazia. O manifesto diz a
// verdade, e e o que a tela mostra: sem isso a lista so poderia repetir a
// suposicao, que e o mesmo que nao informar nada.
//
// Roda em fio proprio e UMA vez por lista: sao N viagens, e faze-las no
// arranque atrasaria a primeira tela por addon configurado.
static pthread_t threadProbe;
static int probeLive;

static void capabilitiesOfManifest(int i, const char *body_text) {
  const char *r = strstr(body_text, "\"resources\"");
  int cat = 0, str = 0, sub = 0, meta = 0;
  // O ID E O NOME VEM PRIMEIRO, ANTES DE QUALQUER RETORNO CEDO.
  //
  // Estavam no fim da funcao, depois de tres `return` que dependem de
  // "resources" — um campo que o protocolo pede mas que addon real as vezes
  // omite ou escreve de forma que este leitor nao alcanca. Nesse caso o addon
  // ficava PARA SEMPRE sem id, addons_base_by_id devolvia "" e as pastas de
  // colecao da conta abriam sem nenhuma fileira (issue #10). As capacidades
  // seguem sendo suposicao otimista quando o campo nao da para ler, que e o
  // que `sondado` distingue.
  // O "id" DA RAIZ, e nao o primeiro "id" do documento: um manifesto Stremio
  // tem "id" tambem dentro de catalogs[] e de behaviorHints. Ver js_text_root
  // em js.h, que e onde este leitor mora agora — o TMDB precisou do mesmo.
  // O HOST, redigido, ANTES do resto. Sem ele nao da para dizer de onde um
  // addon fala, e "de onde?" e a primeira pergunta quando um addon funciona
  // num aparelho e nao no outro. O caminho fica de fora porque nele viaja
  // credencial — o Xperience embute um JWT ali; ver net_url_public em net.h.
  { char sec[120];
    printf("[addons] %s: de %s\n", addon[i].name_str,
           net_url_public(addons_base(i), sec, sizeof sec)); }
  if (js_text_root(body_text, "id", addon[i].id, sizeof addon[i].id))
    printf("[addons] %s: id do manifesto = %s\n", addon[i].name_str, addon[i].id);
  // js_text_root, e nao js_text: exatamente a mesma armadilha que o
  // comentario acima descreve para o "id", repetida na instrucao seguinte. Um
  // manifesto Stremio tem "name" tambem dentro de cada catalogs[], e o leitor
  // solto pega o PRIMEIRO do documento. O Bingecat declara um catalogo chamado
  // "search" e o addon inteiro passava a se chamar "search" — no log, na folha
  // de fileiras dos Ajustes e em qualquer lugar que mostre de onde a fileira
  // veio.
  { char name_str[64];
    if (js_text_root(body_text, "name", name_str, sizeof name_str) && name_str[0]) {
      size_t size = strlen(name_str);
      // O apelido configurado pode distinguir duas instancias: "AIOStreams |
      // Idioma Original" e "AIOStreams | PT-BR". O nome curto do manifesto
      // nao deve apagar essa distincao. Nomes genericos ou incorretos, como
      // o antigo "search", sao corrigidos pelo manifesto.
      if (!addon[i].nameBase[0] || !strcmp(addon[i].nameBase, "Addon") ||
          !strcmp(addon[i].nameBase, "search") ||
          strncmp(addon[i].nameBase, name_str, size) ||
          (addon[i].nameBase[size] && addon[i].nameBase[size] != ' ' &&
           addon[i].nameBase[size] != '|'))
        snprintf(addon[i].nameBase, sizeof addon[i].nameBase, "%s", name_str);
      updateNames();
    } }
  // CATALOGOS DE CANAL, antes do retorno cedo de "resources": um manifesto
  // sem resources legivel ainda declara catalogs[], e o guia precisa deles.
  { const char *p = js_array(body_text, NULL, "catalogs");
    addon[i].nChannel = 0;
    while (p && addon[i].nChannel < ADD_CHANNEL_MAX) {
      const char *f = js_end(p);
      AddCatChannel c;
      memset(&c, 0, sizeof c);
      js_text(p, f, "type", c.kind, sizeof c.kind);
      js_text(p, f, "id",   c.id,   sizeof c.id);
      js_text_root_em(p, f, "name", c.name_str, sizeof c.name_str);
      if (c.id[0] && (!strcasecmp(c.kind, "channel") || !strcasecmp(c.kind, "tv") ||
                      !strcasecmp(c.kind, "channels") || !strcasecmp(c.kind, "live") ||
                      !strcasecmp(c.kind, "iptv")))
        addon[i].channel[addon[i].nChannel++] = c;
      p = js_next(f);
    }
    addon[i].channelRead = 1; }
  if (!r) {
    printf("[addons] %s: manifest without readable \"resources\"; capabilities are assumed\n",
           addon[i].name_str);
    fflush(stdout);
    return;
  }
  // Pular a CHAVE e ir ao valor. MEDIDO na TV: js_end sobre a aspa de
  // "resources" devolve o proprio ponteiro, o trecho ficava vazio e TODO addon
  // virava catalogo=0 stream=0 legenda=0 — a primeira busca de fontes (antes
  // da sonda) achava 38, e a partir da segunda nenhum addon era consultado.
  r = strchr(r + 11, ':');
  if (!r) return;
  r++;
  while (*r == ' ' || *r == '\n' || *r == '\t') r++;
  // O campo aceita duas formas no protocolo Stremio: lista de strings
  // ("catalog") e lista de objetos ({"name":"stream",...}). Procurar o NOME
  // solto cobre as duas sem escrever dois analisadores.
  //
  // SEM CAIXA (#83): alguns manifestos usam "Stream"/"Catalog". strstr
  // case-sensitive marcava stream=0 e o addon sumia da folha de fontes.
  { const char *end_pos = js_end(r);
    if (!end_pos) end_pos = body_text + strlen(body_text);
    { size_t n = (size_t)(end_pos - r);
      char *span = malloc(n + 1);
      size_t k;
      if (!span) return;
      memcpy(span, r, n); span[n] = 0;
      for (k = 0; k < n; k++)
        span[k] = (char)tolower((unsigned char)span[k]);
      cat = strstr(span, "catalog")   != NULL;
      str = strstr(span, "stream")    != NULL;
      sub = strstr(span, "subtitles") != NULL;
      meta = strstr(span, "meta")     != NULL;
      free(span); } }
  addon[i].catalog = cat;
  addon[i].source2    = str;
  addon[i].subtitle  = sub;
  addon[i].meta     = meta;
  addon[i].probed  = 1;
  printf("[addons] %s: catalog=%d stream=%d subtitle=%d\n",
         addon[i].name_str, cat, str, sub);
  fflush(stdout);
}

// UNIFICACAO COM O CACHE DE MANIFESTO DA DESCOBERTA (discovery.c: maniCache).
//
// Antes esta sonda baixava manifest.json por conta propria, sem saber que a
// descoberta (desc_start/desc_repeat) muitas vezes ja tinha acabado de
// baixar o MESMO manifesto na mesma versao de lista — dois GET identicos, as
// vezes na mesma rodada de arranque. `desc_manifest_cache_get` primeiro
// evita o download quando a descoberta ja fez o trabalho; `_guardar` no fim
// deixa o corpo disponivel para a descoberta reaproveitar, se ela pedir depois
// (mesma url + mesma addons_version()).
//
// FIO: continua sendo o fio proprio da sonda (threadProbe). A cache em si e
// protegida por uma trava dentro de discovery.c (maniLock) — as duas
// funcoes publicas tomam e soltam essa trava sozinhas, entao chamar daqui, de
// um fio diferente do da descoberta, e seguro por construcao. Nenhuma rede
// nasce dentro da trava: so memcpy de um buffer pequeno.
static void *probe(void *u) {
  int i;
  unsigned version = addons_version();
  (void)u;
  for (i = 0; i < nAddon; i++) {
    char url[ADD_REQUEST_URL_MAX], *body_text;
    if (addon[i].probed) continue;
    if (!addons_build_url(i, "/manifest.json", url, sizeof url)) continue;
    body_text = desc_manifest_cache_get(url, version);
    if (body_text) {
      printf("[addons] %s: manifest from the discovery cache (no network)\n", addon[i].name_str);
    } else {
      body_text = net_download(url, 12);
      if (!body_text) {
        // Sem resposta NAO vira "nao fornece nada": ficaria um addon bom apagado
        // da lista por uma falha de rede. Fica como estava, por sondar.
        printf("[addons] manifest without reply: %s\n", addon[i].name_str);
        continue;
      }
      // Deixa a copia para a descoberta, se ela pedir depois. Nao toma posse
      // de `corpo`: a sonda continua dona dele e libera embaixo, como sempre.
      desc_manifest_cache_store(url, version, body_text);
    }
    capabilitiesOfManifest(i, body_text);
    free(body_text);
  }
  probeLive = 0;
  return NULL;
}

void addons_manifest_read(int i, const char *body_text) {
  if (i < 0 || i >= nAddon || !body_text || !*body_text) return;
  capabilitiesOfManifest(i, body_text);
}

void addons_probe_manifests(void) {
  if (probeLive || nAddon <= 0) return;
  probeLive = 1;
  if (pthread_create(&threadProbe, NULL, probe, NULL) != 0) probeLive = 0;
  else pthread_detach(threadProbe);
}

void addons_subtitles_restart(void) {
  char id[64], tp[16],filename[512],hash[64];uint64_t size;
  pthread_mutex_lock(&subLock);
  snprintf(filename,sizeof filename,"%s",subFilename);snprintf(hash,sizeof hash,"%s",subHash);size=subSize;
  snprintf(id, sizeof id, "%s", subId);
  snprintf(tp, sizeof tp, "%s", subKind);
  // Zerar o alvo e o que desarma a guarda de "mesmo pedido" logo abaixo; a
  // geracao nova faz o fio vivo, se houver, descartar o que ja tinha juntado.
  subId[0] = 0; subKind[0] = 0;
  nLegs = 0;
  subGen++;
  pthread_mutex_unlock(&subLock);
  if (id[0]) addons_fetch_subtitles_source(id,tp[0]?tp:"movie",filename,hash,size);
}

void addons_fetch_subtitles(const char *imdb,const char *kind) {
  addons_fetch_subtitles_source(imdb,kind,NULL,NULL,0);
}
void addons_fetch_subtitles_source(const char *imdb,const char *kind,
    const char *filename,const char *hash,uint64_t size) {
  int series2, join = 0;
  char id[64], tp[16];
  if (!nAddon || !imdb || !*imdb) return;
  series2 = kind && !strcmp(kind, "series");
  if (series2 && !strchr(imdb, ':'))
    snprintf(id, sizeof id, "%s:1:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  snprintf(tp, sizeof tp, "%s", series2 ? "series" : "movie");

  pthread_mutex_lock(&subLock);
  int same=!strcmp(id,subId) && !strcmp(tp,subKind);
  int sourceChanged=filename && (strcmp(filename,subFilename) || strcmp(hash?hash:"",subHash) || size!=subSize);
  if(same && !sourceChanged && (threadSubLive || nLegs>0)) {
    pthread_mutex_unlock(&subLock);
    return;
  }
  if(!same || filename) {
    snprintf(subFilename,sizeof subFilename,"%s",filename?filename:"");
    snprintf(subHash,sizeof subHash,"%s",hash?hash:"");subSize=size;
  }
  snprintf(subId, sizeof subId, "%s", id);
  snprintf(subKind, sizeof subKind, "%s", tp);
  subGen++;subVersion++;
  nLegs = 0;
  if (threadSubLive) { pthread_mutex_unlock(&subLock); return; }
  join = threadSubCreated;
  pthread_mutex_unlock(&subLock);

  if (join) pthread_join(threadSub, NULL);
  pthread_mutex_lock(&subLock);
  threadSubCreated = 0;
  subStop = 0;
  threadSubLive = 1;
  if (pthread_create(&threadSub, NULL, fetchSubtitles, NULL) != 0) threadSubLive = 0;
  else threadSubCreated = 1;
  pthread_mutex_unlock(&subLock);
}

// UM FIO POR ADDON DE FONTE.
//
// MEDIDO NA TV, na sessao do dono: 16,5 s entre abrir o titulo e ter uma fonte
// escolhida (detail_open 51098 -> fonte escolhida 67659). Eram consultas em
// SERIE com 25 s de timeout cada; um addon lento atrasa todos os outros, e a
// tela fica com "buscando" o tempo todo.
//
// Os addons sao independentes e `extrair` so escreve no balde que recebe, entao
// cada um le no proprio. A ORDEM e preservada na juncao: ela decide qual fonte
// o automatico ve primeiro, e trocar a ordem trocaria a fonte escolhida.
//
// QUATRO TAMBEM NO TIZEN. Na 1.3.4-rc1 eram 2 la (#72): a hipotese era que
// os fios/Workers travavam o fio principal. Os dados a derrubaram — a causa
// era o decode de imagem, e com ele fora do fio principal a rc1 ficou fluida
// com os mesmos addons. O que sobrou de 2 fios foi o efeito colateral: com
// seis addons e um deles preso nos 25 s, a lista de fontes so fechava na
// terceira rodada ("some streams take a very long time to open, especially
// the first time", rawldon na rc1). O fio de rede passa a vida esperando o
// socket; nao e ele que custa.
// NV_ADD_THREADS por -D: a build de comparacao do #80 (rawldon: "v1.3.4, now
// it's back to freezing") volta a 2 no Tizen para isolar se foi isto.
#ifdef NV_ADD_THREADS
#define ADD_THREADS NV_ADD_THREADS
#elif defined(__EMSCRIPTEN__)
// 2 NO TIZEN (1.3.5): a rc1 (2 fios) foi "lisa" no AU7000 e a 1.3.4 (4 fios,
// junto com o GIF a 3 quadros) voltou a travar (#80). Nao esta provado qual
// dos dois foi; os dois voltam ao valor da rc1 e o longtask do [navegador]
// e quem separa.
#define ADD_THREADS 2
#else
#define ADD_THREADS 4
#endif

typedef struct {
  int    idx;                 // qual addon
  Stream *found;
  int    n;
  int    answered;           // 1 = veio corpo (mesmo com 0 fontes)
  int    reconfigure;        // addon retornou um aviso no lugar de um video
} BucketSource;

// O QUE A ULTIMA BUSCA REAL VIU, para a folha de fontes vazia dizer a causa
// (B6/#107 e D5). A folha so dizia "Nenhuma fonte direta disponivel", e tres
// situacoes diferentes davam essa mesma frase:
//   - id 1504 (#107): 4 addons de fonte consultados, os 4 responderam
//     {"streams":[]} (14 bytes) — o titulo nao existe neles;
//   - id 1220 (rel. 22 §2): a conta tem 2 addons e NENHUM declara stream — nao
//     havia a quem perguntar;
//   - addon fora do ar (FrostView com 408, 18/09): "sem resposta".
// Cada uma pede uma acao diferente de quem esta no sofa (esperar, instalar
// um addon, recarregar), e a frase unica nao dizia qual.
//
// Escrito pelo fio de `buscar` ANTES do atomic_store de `estado`, lido pela UI
// depois de ver o estado mudar: a mesma ordem que ja publica `resultado`.
// `valido` = 0 quando a lista veio do cache/prefetch (nao se sabe quem
// respondeu) — ai a folha cai na frase generica.
typedef struct {
  int valid;
  int installed, withSource, onWithSource;   // da lista
  int queried, replied, noReply, withSources;   // da consulta
  char mute[64], empty[64], reconfigure[64];
} Summary;
static Summary summary;

// UMA CONSULTA INTEIRA, com tudo que os fios dela compartilham. Era um punhado
// de estaticos (baldes, nextBucket, targetId, targetKind), o que amarrava o modulo
// a UMA consulta por vez: o prefetch dos vizinhos do guia (source_cache.c)
// precisa consultar sem tocar no alvo da busca real, entao o estado passou a
// viajar aqui e cada consulta tem o seu. A trava e por consulta tambem: duas
// consultas ao mesmo tempo nao disputam nada.
typedef struct {
  const char *id, *kind, *kindAlt;
  BucketSource *buckets;
  int nBuckets, nextBucket;
  int (*cancelled)(void *);   // NULL = nunca cancela
  void *ctx;
  pthread_mutex_t lock;
} Query;

// O NOME DE TIPO DE CANAL QUE O MANIFESTO DO ADDON USA: "tv", "channel" ou
// NULL (manifesto nao lido, ou nenhum catalogo de canal). Sai de catalogs[],
// que capabilitiesOfManifest ja guarda para o guia: FrostView declara
// "channel", IPTV Bridge e Meu Futebol "tv". Devolve a literal, nunca o campo
// do addon, porque o fio que le nao segura trava nenhuma.
static const char *kindChannelDeclared(int i) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].channelRead) return NULL;
  for (k = 0; k < addon[i].nChannel; k++) {
    if (!strcasecmp(addon[i].channel[k].kind, "channel")) return "channel";
    if (!strcasecmp(addon[i].channel[k].kind, "tv")) return "tv";
  }
  return NULL;
}

static int containsNoBox(const char *text, const char *span) {
  size_t n = strlen(span);
  if (!text || !n) return 0;
  for (; *text; text++)
    if (!strncasecmp(text, span, n)) return 1;
  return 0;
}

static int noticeConfigStale(const Stream *s) {
  return s && (containsNoBox(s->label2, "OBSOLETE CONFIGURATION") ||
               containsNoBox(s->title_text, "OBSOLETE CONFIGURATION") ||
               containsNoBox(s->description, "OBSOLETE CONFIGURATION"));
}

static int filterNotices(Stream *sources, int n, int *reconfigure) {
  int i, k = 0;
  for (i = 0; i < n; i++) {
    if (noticeConfigStale(&sources[i])) {
      *reconfigure = 1;
      continue;
    }
    if (k != i) sources[k] = sources[i];
    k++;
  }
  return k;
}

static void *threadSources(void *u) {
  Query *c = u;
  for (;;) {
    int my, i, n;
    char url[ADD_REQUEST_URL_MAX], *body_text;
    const char *t1, *t2;
    Stream *found;
    pthread_mutex_lock(&c->lock);
    if (c->nextBucket >= c->nBuckets) { pthread_mutex_unlock(&c->lock); return NULL; }
    my = c->nextBucket++;
    pthread_mutex_unlock(&c->lock);
    // Cancelamento entre um addon e outro: o download em curso nao se
    // interrompe (libcurl), mas o proximo nem comeca.
    if (c->cancelled && c->cancelled(c->ctx)) continue;
    i = c->buckets[my].idx;
    // O NOME QUE O MANIFESTO DECLARA VAI PRIMEIRO (issue #112). Ver
    // kindChannelDeclared: o FrostView declara "channel" e o app perguntava
    // "tv" antes, gastando uma viagem inteira por canal aberto so para
    // receber a lista vazia que agora dispara o segundo nome logo abaixo.
    { const char *dec = c->kindAlt && c->kindAlt[0] ? kindChannelDeclared(i) : NULL;
      t1 = c->kind; t2 = c->kindAlt;
      if (dec && !strcmp(dec, c->kindAlt)) { t1 = c->kindAlt; t2 = c->kind; } }
    { char resource[160];
      snprintf(resource, sizeof resource, "/stream/%s/%s.json", t1, c->id);
      if (!addons_build_url(i, resource, url, sizeof url)) continue; }
    // 12 s e nao 25: com os addons em paralelo o timeout deixa de ser somado,
    // mas continua sendo o tempo que o dono espera pelo mais lento.
    body_text = net_download(url, 12);
    found = NULL; n = 0;
    if (body_text) n = stream_extract(body_text, addon[i].name_str, &found);
    if (n > 0) n = filterNotices(found, n, &c->buckets[my].reconfigure);
    // CANAL AO VIVO TEM DOIS NOMES DE TIPO NO PROTOCOLO, e addons diferentes
    // usam nomes diferentes.
    //
    // MEDIDO em 18/09 contra o addon de um relato ("canal aparece no guia e nao
    // abre", com "Could not open the source" na tela):
    //   /stream/tv/meufutebol:premiereclubes.json       -> 200
    //   /stream/channel/meufutebol:premiereclubes.json  -> 404
    // O manifesto dele declara "types":["tv"]. O app pedia SEMPRE "channel"
    // (app.c), entao a resposta era 404, "sem resposta", nenhuma fonte, e o
    // erro aparecia sem o player nunca ter tentado.
    //
    // Trocar "channel" por "tv" e so mover o defeito para quem usa o outro
    // nome. Entao pergunta-se o SEGUNDO nome ao addon que nao trouxe fonte
    // com o primeiro — E "NAO TROUXE" INCLUI A LISTA VAZIA, nao so a falta de
    // resposta (issue #112). MEDIDO em 22/09 com curl contra o FrostView TV,
    // manifesto "types":["channel"]:
    //   /stream/tv/cs:channel:axn.json       -> 200 {"streams":[]}  (14 bytes)
    //   /stream/channel/cs:channel:axn.json  -> 200 com 4 fontes
    // O 200 vazio passava pelo `if (!corpo)` antigo, o segundo nome nunca era
    // perguntado e TODO canal do FrostView dava "nenhuma fonte serve" — nos
    // dois alvos, porque este caminho nao tem ramo de plataforma (o log do
    // #112 e de uma Samsung, mas a URL e montada igual na LG). Com e sem
    // Origin: null e User-Agent a resposta e a mesma, byte a byte.
    if (n <= 0 && t2 && t2[0] && !(c->cancelled && c->cancelled(c->ctx))) {
      char *alt;
      { char resource[160];
        snprintf(resource, sizeof resource, "/stream/%s/%s.json", t2, c->id);
        if (!addons_build_url(i, resource, url, sizeof url)) continue; }
      alt = net_download(url, 12);
      if (alt) {
        Stream *a2 = NULL;
        int n2 = stream_extract(alt, addon[i].name_str, &a2);
        if (n2 > 0) n2 = filterNotices(a2, n2, &c->buckets[my].reconfigure);
        // O segundo so substitui o primeiro quando traz fonte, ou quando o
        // primeiro nem respondeu: um 404 no segundo nome nao apaga o "respondeu
        // vazio" do primeiro, que e o que a mensagem de erro vai citar.
        if (n2 > 0 || !body_text) {
          free(found); free(body_text);
          found = a2; n = n2; body_text = alt;
          printf("[addons] %s: answered as \"%s\" (not as \"%s\")\n",
                 addon[i].name_str, t2, t1);
        } else { free(a2); free(alt); }
      }
    }
    if (!body_text) { free(found); printf("[addons] %s: no reply\n", addon[i].name_str); continue; }
    c->buckets[my].answered = 1;
    c->buckets[my].n = n;
    c->buckets[my].found = found;
    printf("[addons] %s: %d sources (%u bytes)\n",
           addon[i].name_str, c->buckets[my].n, (unsigned)strlen(body_text));
    // RESPOSTA CURTA SEM FONTE VAI PARA O LOG. No registro 1504 havia
    // "Torrentio TB: 0 fontes (75 bytes)": 75 bytes nao sao {"streams":[]}
    // (14), e provavelmente e o addon dizendo por que (chave de debrid
    // invalida, limite) — mas o log nao guardava o texto. Ate 200 bytes
    // porque acima disso e lista de verdade que o parser recusou, e o que
    // falta ali e outra coisa; 80 bytes cabem numa mensagem de erro de addon.
    // Corpo de addon nao leva a chave dele (ela vai no caminho da URL, que
    // aqui nao se imprime); quebra de linha vira espaco para ficar numa linha.
    if (c->buckets[my].n == 0 && c->buckets[my].reconfigure)
      printf("[addons] %s: server asked for reconfiguration\n", addon[i].name_str);
    else if (c->buckets[my].n == 0 && strlen(body_text) <= 200) {
      char sample[81];
      size_t k;
      snprintf(sample, sizeof sample, "%s", body_text);
      for (k = 0; sample[k]; k++)
        if ((unsigned char)sample[k] < ' ') sample[k] = ' ';
      printf("[addons] %s: reply without sources: %s\n", addon[i].name_str, sample);
    }
    free(body_text);
  }
}

// O segundo nome de tipo de canal ao vivo; "" para os demais. Ver threadSources.
static const char *kindAlternative(const char *kind) {
  if (!strcmp(kind, "tv"))      return "channel";
  if (!strcmp(kind, "channel")) return "tv";
  return "";
}

static int run_query(const char *id, const char *kind, const char *base, int threads,
                     int (*cancelled)(void *), void *ctx, Stream **out2,
                     Summary *rs) {
  Query c;
  Stream *found = NULL;
  int n = 0, i, q;
  *out2 = NULL;
  if (!id || !*id || !kind || !*kind || nAddon <= 0) return 0;
  memset(&c, 0, sizeof c);
  c.id = id; c.kind = kind; c.kindAlt = kindAlternative(kind);
  c.cancelled = cancelled; c.ctx = ctx;
  pthread_mutex_init(&c.lock, NULL);
  c.buckets = calloc((size_t)nAddon, sizeof(BucketSource));
  if (c.buckets) {
    // SO O ADDON DE ORIGEM, quando se sabe qual e. Comparacao por base
    // normalizada — "<base>" e "<base>/manifest.json" sao o mesmo addon.
    if (base && *base) {
      char target[ADD_URL_MAX], mine[ADD_URL_MAX];
      baseNormalized(base, target, sizeof target);
      for (i = 0; i < nAddon; i++) {
        if (!addon[i].active || !addon[i].source2) continue;
        baseNormalized(addon[i].base, mine, sizeof mine);
        if (!strcmp(mine, target)) c.buckets[c.nBuckets++].idx = i;
      }
    }
    // Sem origem conhecida, ou origem que nao esta (mais) na lista: todos,
    // como sempre. Melhor perguntar a mais do que nao perguntar a ninguem.
    if (c.nBuckets == 0)
      for (i = 0; i < nAddon; i++)
        if (addon[i].active && addon[i].source2) c.buckets[c.nBuckets++].idx = i;
  }

  // QUEM FICOU DE FORA, E POR QUE (issue #83).
  //
  // Um addon nao consultado nao imprime NADA: nem "N fontes", nem "sem
  // resposta". No log do usuario ele some, e "desligado na conta" fica
  // indistinguivel de "consultado e nao respondeu" — que e exatamente a
  // duvida do #83 ("either the addons aren't being searched or frostview
  // might be overriding the two others"). MEDIDO nos registros 1.3.12 do D1:
  // no id 1383 o manifesto do PenguPlay diz stream=1 e ele nao aparece em
  // NENHUMA das sete consultas da sessao; nao ha como dizer, pelo log, se foi
  // `ativo` ou `fonte` que o barrou.
  //
  // UMA VEZ POR VERSAO DE LISTA, e nao por consulta: a mesma resposta em toda
  // abertura de titulo seria ruido, e a lista so muda quando muda.
  //
  // SO NA BUSCA AMPLA. Com origem conhecida (canal do guia) a consulta vai de
  // proposito a um addon so, e contar "1 de 16" ali seria alarme falso.
  //
  // Os dois estaticos ficam sem trava de proposito: o prefetch e a busca real
  // podem entrar aqui ao mesmo tempo, e o pior que acontece e a folha sair
  // duas vezes. Uma trava para nao repetir uma linha de log custaria mais do
  // que vale.
  { static unsigned lastSheet;
    static int sheetDone;
    if (!(base && *base) && (!sheetDone || lastSheet != versionList)) {
      lastSheet = versionList; sheetDone = 1;
      for (i = 0; i < nAddon; i++) {
        if (addon[i].active && addon[i].source2) continue;
        printf("[addons] left out of the source search: %s (%s)\n", addon[i].name_str,
               !addon[i].active ? "off" :
               addon[i].probed ? "the manifest doesn't declare stream"
                                : "no manifest yet");
      }
      printf("[addons] %d of %d queried for sources\n", c.nBuckets, nAddon);
      fflush(stdout);
    } }

  if (c.buckets && c.nBuckets > 0) {
    pthread_t f[ADD_THREADS];
    int created = 0;
    if (threads > ADD_THREADS) threads = ADD_THREADS;
    for (q = 0; q < threads && q < c.nBuckets; q++)
      if (pthread_create(&f[created], NULL, threadSources, &c) == 0) created++;
    if (!created) threadSources(&c);          // sem fios: em serie, mesmo resultado
    for (q = 0; q < created; q++) pthread_join(f[q], NULL);
    // Junta NA ORDEM DOS ADDONS, que e a ordem em que o dono os instalou.
    for (q = 0; q < c.nBuckets; q++) {
      int k = c.buckets[q].n;
      if (rs) {
        const char *name_str = addon[c.buckets[q].idx].name_str;
        rs->queried++;
        if (!c.buckets[q].answered) {
          if (!rs->noReply++) snprintf(rs->mute, sizeof rs->mute, "%s", name_str);
        } else if (k > 0) rs->withSources++;
        else if (c.buckets[q].reconfigure && !rs->reconfigure[0])
          snprintf(rs->reconfigure, sizeof rs->reconfigure, "%s", name_str);
        else if (!rs->replied++) snprintf(rs->empty, sizeof rs->empty, "%s", name_str);
      }
      if (k > 0) {
        Stream *tmp = realloc(found, sizeof(Stream) * (size_t)(n + k));
        if (tmp) { found = tmp;
          memcpy(found + n, c.buckets[q].found, sizeof(Stream) * (size_t)k);
          n += k;
        } else printf("[addons] not enough memory for %d sources\n", k);
      }
      free(c.buckets[q].found);
    }
  }
  free(c.buckets);
  pthread_mutex_destroy(&c.lock);
  // Cancelada, a lista pode estar pela metade: nao e resposta, e lixo.
  if (cancelled && cancelled(ctx)) { free(found); return -1; }
  *out2 = found;
  return n;
}

int addons_query(const char *id, const char *kind, const char *base, int threads,
                     int (*cancelled)(void *), void *ctx, Stream **out2) {
  return run_query(id, kind, base, threads, cancelled, ctx, out2, NULL);
}

int addons_query_counting(const char *id, const char *kind, int threads,
                              int (*cancelled)(void *), void *ctx, Stream **out2,
                              int *replied) {
  Summary rs;
  int n;
  memset(&rs, 0, sizeof rs);
  n = run_query(id, kind, NULL, threads, cancelled, ctx, out2, &rs);
  if (replied) *replied = rs.queried - rs.noReply;
  return n;
}

// Contagens da LISTA (nao da consulta), para "nao ha a quem perguntar".
static void summaryDaList(Summary *rs) {
  int i;
  memset(rs, 0, sizeof *rs);
  rs->valid = 1;
  rs->installed = nAddon;
  for (i = 0; i < nAddon; i++) {
    if (!addon[i].source2) continue;
    rs->withSource++;
    if (addon[i].active) rs->onWithSource++;
  }
}

// Frases curtas, uma por causa. `responderam` conta so quem respondeu SEM
// fonte: quem trouxe fonte nao explica lista vazia (se ha fonte e a lista
// esta vazia, a causa e o descarte de torrent sem debrid, e quem diz isso e
// streams.c).
//
// CANAL TEM FRASE PROPRIA (issue #112). "nao tem este titulo" le como se o
// canal nao existisse no addon; o que o FrostView diz com {"streams":[]} e que
// AGORA nao ha link para ele — os mesmos canais voltam a ter fonte depois.
int addons_reason_empty(char *dst, unsigned n) {
  const Summary *r = &summary;
  int channel = !strcmp(targetKind, "tv") || !strcmp(targetKind, "channel");
  if (!dst || !n || !r->valid) return 0;
  if ((!r->installed || !r->withSource) && !plugins_active())
    snprintf(dst, n, "%s", i18n("No source add-on installed"));
  else if (!r->onWithSource && !plugins_active())
    snprintf(dst, n, "%s", i18n("Source add-ons are turned off"));
  else if (!r->queried || r->withSources)
    return 0;
  else if (r->reconfigure[0])
    snprintf(dst, n, i18n("Reconfigure %s on the add-on's website"), r->reconfigure);
  else if (!r->noReply && channel)
    r->replied == 1
      ? snprintf(dst, n, i18n("%s has no source for this channel right now"), r->empty)
      : snprintf(dst, n, i18n("%d add-ons answered: none has a source for this channel right now"), r->replied);
  else if (!r->noReply)
    r->replied == 1
      ? snprintf(dst, n, i18n("%s answered: it doesn't have this title"), r->empty)
      : snprintf(dst, n, i18n("%d add-ons answered: none has this title"), r->replied);
  else if (!r->replied)
    r->noReply == 1
      ? snprintf(dst, n, i18n("%s didn't answer"), r->mute)
      : snprintf(dst, n, i18n("%d add-ons didn't answer"), r->noReply);
  else
    snprintf(dst, n, i18n("%d without this title · %d didn't answer"),
             r->replied, r->noReply);
  return 1;
}

static void *fetch(void *u) {
  Stream *found = NULL;
  int n;
  (void)u;
  Summary rs;
  milestone("addons: consulta inicio");
  summaryDaList(&rs);
  n = run_query(targetId, targetKind, threadBase, ADD_THREADS, NULL, NULL, &found, &rs);
  if (n < 0) n = 0;
  if ((!strcmp(targetKind,"movie") || !strcmp(targetKind,"series")) && plugins_active()) {
    if (n > 0 && found) {
      partialResult = malloc((size_t)n * sizeof *partialResult);
      if (partialResult) {
        memcpy(partialResult, found, (size_t)n * sizeof *partialResult);
        nPartial = n;
        atomic_store(&partialReady, 1);
      }
    }
    Stream *extras=NULL;
    int ne=plugins_query(targetId,targetKind,&extras);
    if(ne>0) {
      Stream *together=realloc(found,(size_t)(n+ne)*sizeof *together);
      if(together) {found=together;memcpy(found+n,extras,(size_t)ne*sizeof *extras);n+=ne;}
      free(extras);
    }
  }
  summary = rs;
  milestone(n ? "addons: fontes recebidas" : "addons: nenhuma fonte");
  // O canal que vai ao ar fica no cache para o zap de VOLTA. Filme e serie
  // nao entram (source_cache_store decide pelo tipo).
  source_cache_store(targetId, targetKind, found, n);
  result = found; nResult = n;
  printf("[addons] total %d\n", n);
  fflush(stdout);
  atomic_store(&state, n ? ADD_READY : ADD_EMPTY);
  return NULL;
}

// A busca real do alvo corrente vai a rede. Chamado com threadLive == 0.
static void fireSearch(void) {
  // Pedido real tem prioridade: o prefetch em curso (de OUTRO canal — o deste
  // teria sido adotado em addons_fetch) larga os addons que faltam.
  source_cache_yield();
  avail_yield();
  state = ADD_FETCHING;
  threadLive = 1;
  snprintf(threadBase, sizeof threadBase, "%s", targetBase);
  targetBase[0] = 0;   // consumida: origem e do pedido, nao de sessao
  if (pthread_create(&thread, NULL, fetch, NULL) != 0) { threadLive = 0; state = ADD_STOPPED; }
}

// Diz de que addon o PROXIMO alvo veio. Chamar ANTES de addons_fetch; a
// busca seguinte consome e zera — origem e do pedido, nao de sessao.
void addons_set_origin(const char *base) {
  snprintf(targetBase, sizeof targetBase, "%s", base ? base : "");
}

void addons_fetch(const char *imdb, const char *kind) {
  int series2;
  if (!imdb || !*imdb) return;
  summary.valid = 0;
  // Recusa de conta do debrid vale por busca: a nova volta a tentar todos.
  debrid_new_search();
  if (!nAddon && !plugins_active()) {
    stream_set_list(NULL, 0); summaryDaList(&summary); state = ADD_EMPTY; return;
  }
  if (threadLive) {
    if (strcmp(imdb, targetId) || strcmp(kind ? kind : "movie", targetKind)) {
      snprintf(pendId, sizeof pendId, "%s", imdb);
      snprintf(pendKind, sizeof pendKind, "%s", kind ? kind : "movie");
    }
    return;
  }
  // Um pedido novo desfaz a espera pelo prefetch do anterior; o prefetch em si
  // segue ou cede conforme o que vem abaixo.
  adopted = 0;
  stream_set_list(NULL, 0);
  series2 = kind && !strcmp(kind, "series");
  // Serie SEM episodio devolve lista vazia, com HTTP 200 e sem erro nenhum
  // (medido: 14 bytes de resposta). O identificador tem de ser
  // "tt1234567:temporada:episodio". Como o catalogo ainda nao traz lista de
  // episodios, assume T1E1 — e o mesmo lugar onde o episodio real entra quando
  // houver.
  if (series2 && !strchr(imdb, ':'))
    snprintf(targetId, sizeof targetId, "%s:1:1", imdb);
  else
    snprintf(targetId, sizeof targetId, "%s", imdb);
  snprintf(targetKind, sizeof targetKind, "%s", kind && *kind ? kind : "movie");
  { int t = 0, e = 0; const char *dp = strchr(targetId, ':');
    if (dp) sscanf(dp + 1, "%d:%d", &t, &e);
    debrid_set_episode(t, e); }
  // O CACHE ANTES DA REDE. Canal que o guia engatilhou (ou que acabou de sair
  // do ar) responde daqui, sem fio nenhum; canal cujo prefetch esta na rede
  // AGORA e adotado — esperar o que ja esta a caminho e mais curto que repetir
  // as mesmas requisicoes, e addons_state publica quando chegar.
  { Stream *l; int n;
    int r = source_cache_take(targetId, targetKind, &l, &n);
    if (r == FC_HIT) {
      printf("[addons] %s: %d sources from cache\n", targetId, n);
      stream_set_list(l, n);
      free(l);
      state = n ? ADD_READY : ADD_EMPTY;
      return;
    }
    if (r == FC_EM_PROGRESS) {
      printf("[addons] %s: prefetch in progress, waiting for it\n", targetId);
      adopted = 1;
      state = ADD_FETCHING;
      return;
    } }
  fireSearch();
}

void addons_end(void) {
  int joinSub;
  source_cache_end();
  adopted = 0;
  if (threadLive) pthread_join(thread, NULL);
  threadLive = 0;
  free(partialResult); partialResult = NULL; nPartial = 0;
  atomic_store(&partialReady, 0);
  pthread_mutex_lock(&subLock);
  subStop = 1; subGen++; joinSub = threadSubCreated;
  pthread_mutex_unlock(&subLock);
  if (joinSub) pthread_join(threadSub, NULL);
  pthread_mutex_lock(&subLock);
  threadSubCreated = threadSubLive = 0; nLegs = 0;
  pthread_mutex_unlock(&subLock);
  free(result); result = NULL; nResult = 0;
  state = ADD_STOPPED;
}

// As fontes de colecao da conta trazem addonId (o "id" do manifesto), nao a
// URL. So a sonda sabe o id, entao a resposta e vazia ate ela passar por
// aquele addon — quem chama tenta de novo depois.
const char *addons_base_by_id(const char *id) {
  int i;
  if (!id || !*id) return "";
  for (i = 0; i < nAddon; i++)
    if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].base;
  return "";
}
