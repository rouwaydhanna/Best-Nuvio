// Does what addons_carregar takes from addons.txt end up USABLE?
//
// This test exists because of a silent defect: reading the file filled in name,
// base and the three capabilities and did NOT fill in `ativo`. The addon vector is
// static, born zeroed, so every addon from the file stayed off — and off, in addons.c,
// means "not queried" per source, per subtitle and per
// catalog. On screen it appeared; in the source search it did not exist, with
// not one log line saying why. It is the extreme form of the symptom of issue #83
// ("certain addons not showing").
//
// Only the reader: nothing here goes to the network.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "addons.h"
#include "fontecache.h"

// ---------------------------------------------------------------- double
//
// THE REAL SOURCE SEARCH (addons_buscar -> thread -> addons_estado), with the
// network and the parser swapped for doubles. What is checked is the SUMMARY that the
// empty source sheet uses to state the cause (B6/#107, D5): who was queried,
// who answered empty, who did not answer.
//
// resp[0] is the body of exemplo.test, resp[1] that of antigo.test; NULL = no
// response (rede_baixar returns NULL on failure and on 4xx).
static const char *resp[2];
static int nDebridNovaBusca;
static int pedidosExemplo, pedidosAntigo, fontesPublicadas;
static char nomesPublicados[2][96];

// canal.test imitates the FrostView TV measured in #112: 200 {"streams":[]} for
// /stream/tv/ and the real list for /stream/channel/. `pedidosCanal`
// stores the type of each request, in order, to check which came first.
static const char *respCanalTv, *respCanalChannel;
static char pedidosCanal[200];
char *rede_baixar(const char *url, int s) {
  const char *r;
  (void)s;
  if (strstr(url, "/subtitles/") && strstr(url, "addon-")) {
    char texto[4096];
    size_t usado = 0;
    int id = 0;
    const char *p = strstr(url, "addon-");
    if (p) sscanf(p, "addon-%d", &id);
    usado += (size_t)snprintf(texto+usado, sizeof texto-usado, "{\"subtitles\":[");
    for (int j = 0; j < 20; j++)
      usado += (size_t)snprintf(texto+usado, sizeof texto-usado,
        "%s{\"lang\":\"pt-BR\",\"url\":\"https://legenda.test/%d/%d.srt\","
        "\"subtitleFileName\":\"Teste.%d.srt\"}", j ? "," : "", id, j, j);
    snprintf(texto+usado, sizeof texto-usado, "]}");
    return strdup(texto);
  }
  if (strstr(url, "canal.test")) {
    int tv = strstr(url, "/stream/tv/") != NULL;
    strncat(pedidosCanal, tv ? "tv," : "channel,",
            sizeof pedidosCanal - strlen(pedidosCanal) - 1);
    r = tv ? respCanalTv : respCanalChannel;
    return r ? strdup(r) : NULL;
  }
  if (strstr(url, "exemplo.test")) pedidosExemplo++;
  if (strstr(url, "antigo.test")) pedidosAntigo++;
  r = strstr(url, "exemplo.test") ? resp[0]
    : strstr(url, "antigo.test")  ? resp[1] : NULL;
  return r ? strdup(r) : NULL;
}
// counts one "url" per source; enough to tell an empty list from a full one
int stream_extrair(const char *json, const char *prov, Stream **saida) {
  int n = 0; const char *p = json;
  while ((p = strstr(p, "\"url\"")) != NULL) { n++; p += 5; }
  *saida = n ? calloc((size_t)n, sizeof(Stream)) : NULL;
  for (int i = 0; i < n; i++)
    snprintf((*saida)[i].addonNome, sizeof (*saida)[i].addonNome, "%s", prov);
  if (n && strstr(json, "OBSOLETE CONFIGURATION"))
    snprintf((*saida)[0].descricao, sizeof (*saida)[0].descricao,
             "OBSOLETE CONFIGURATION");
  return n;
}
void stream_definir_lista(const Stream *l, int n) {
  fontesPublicadas = n;
  memset(nomesPublicados, 0, sizeof nomesPublicados);
  for (int i = 0; l && i < n && i < 2; i++)
    snprintf(nomesPublicados[i], sizeof nomesPublicados[i], "%s", l[i].addonNome);
}
void debrid_definir_episodio(int t, int e) { (void)t; (void)e; }
void debrid_nova_busca(void) { nDebridNovaBusca++; }
const char *i18n(const char *s) { return s; }
const char *ling_legenda(void) { return "pt-BR"; }
const char *ling_legenda2(void) { return "en"; }
int ling_casa(const char *a, const char *b) { return !*b || !strcasecmp(a,b); }
int ling_legenda_visivel(const char *codigo) { (void)codigo; return 1; }
const char *ling_nome(const char *s) { return s; }
const char *rede_url_publica(const char *url, char *dst, unsigned tam) {
  snprintf(dst, tam, "%s", url ? url : ""); return dst; }
void marco(const char *s) { (void)s; }
int  fontecache_pegar(const char *id, const char *tipo, Stream **l, int *n) {
  (void)id; (void)tipo; *l = NULL; *n = 0; return FC_NADA; }
void fontecache_guardar(const char *id, const char *tipo, const Stream *l, int n) {
  (void)id; (void)tipo; (void)l; (void)n; }
void fontecache_ceder(void) {}
void fontecache_avancar(void) {}
int plugins_ativos(void) { return 0; }
int plugins_consultar(const char *id, const char *tipo, Stream **saida) {
  (void)id; (void)tipo; *saida = NULL; return 0;
}

// A whole search, waiting for the thread to finish, and the sheet's phrase.
static const char *buscarMotivo(const char *id) {
  static char m[200];
  addons_buscar(id, "movie");
  while (addons_estado() == ADD_BUSCANDO) usleep(1000);
  if (!addons_motivo_vazio(m, sizeof m)) snprintf(m, sizeof m, "(sem causa)");
  return m;
}

static int falhas;

static void conferir(const char *o_que, int obtido, int esperado) {
  if (obtido == esperado) return;
  printf("FALHOU %s: obtido %d, esperado %d\n", o_que, obtido, esperado);
  falhas++;
}

static void conferirTexto(const char *o_que, const char *obtido, const char *esperado) {
  if (!strcmp(obtido, esperado)) return;
  printf("FALHOU %s: obtido \"%s\", esperado \"%s\"\n", o_que, obtido, esperado);
  falhas++;
}

int main(void) {
  char dir[] = "/tmp/nuvio-addonslista-XXXXXX";
  char caminho[600];
  FILE *f;
  int n;

  if (!mkdtemp(dir)) { printf("FALHOU: sem diretorio temporario\n"); return 1; }
  snprintf(caminho, sizeof caminho, "%s/addons.txt", dir);
  f = fopen(caminho, "w");
  if (!f) { printf("FALHOU: sem %s\n", caminho); return 1; }
  // One line per form the file accepts: with the three capability columns,
  // and without them (old format, in which everything is 1 except subtitles).
  fprintf(f, "# comentario ignorado\n");
  fprintf(f, "So legenda\thttps://opensubtitles-v3.strem.io\t0\t0\t1\n");
  fprintf(f, "Fonte e catalogo\thttps://exemplo.test/manifest.json\t1\t1\t0\n");
  fprintf(f, "Formato antigo\thttps://antigo.test\n");
  fclose(f);

  n = addons_carregar(dir);
  conferir("addons lidos", n, 3);

  // WHAT THIS TEST GUARDS: all three are born ON.
  conferir("ativo[0]", addons_ativo(0), 1);
  conferir("ativo[1]", addons_ativo(1), 1);
  conferir("ativo[2]", addons_ativo(2), 1);

  // And the capabilities keep coming from the columns, as before.
  conferir("fonte[0]",   addons_fornece(0, ADD_STREAM),   0);
  conferir("legenda[0]", addons_fornece(0, ADD_LEGENDA), 1);
  conferir("fonte[1]",   addons_fornece(1, ADD_STREAM),   1);
  conferir("catalogo[1] (ativo e catalogo)", addons_tem_catalogo(1), 1);
  // Old format: source and catalog are 1, subtitle 0.
  conferir("fonte[2]",   addons_fornece(2, ADD_STREAM),   1);
  conferir("legenda[2]", addons_fornece(2, ADD_LEGENDA), 0);

  // The base comes out without "/manifest.json" — the same rule as baseNormalizada.
  conferirTexto("base[1]", addons_base(1), "https://exemplo.test");
  conferirTexto("nome[1]", addons_nome(1), "Fonte e catalogo");

  // ---- the cause of the empty sheet
  // 1) id 1504 (#107): all answered {"streams":[]}
  resp[0] = "{\"streams\":[]}"; resp[1] = "{\"streams\":[]}";
  conferirTexto("todos vazios", buscarMotivo("tt0000001"),
                "2 add-ons responderam: nenhum tem este título");
  conferir("debrid_nova_busca por busca", nDebridNovaBusca, 1);
  // 2) one empty, one mute
  resp[1] = NULL;
  conferirTexto("vazio + mudo", buscarMotivo("tt0000002"),
                "1 sem este título · 1 sem resposta");
  // 3) some brought a source: the list is not empty because of the addons
  resp[0] = "{\"streams\":[{\"url\":\"https://x/a.mp4\"}]}";
  conferir("com fonte nao explica vazio",
           strcmp(buscarMotivo("tt0000003"), "(sem causa)"), 0);
  // A stale configuration response from the addon is not a playable link.
  resp[0] = "{\"streams\":[{\"url\":\"https://x/aviso.mp4\",\"description\":\"OBSOLETE CONFIGURATION\"}]}";
  resp[1] = "{\"streams\":[]}";
  conferirTexto("aviso de configuracao", buscarMotivo("tt0000007"),
                "Reconfigure Fonte e catalogo no site do add-on");
  resp[1] = NULL;
  // 4) only one queried, and it does not answer
  addons_alternar(1);                       // "Source and catalog" turned off
  conferirTexto("um mudo", buscarMotivo("tt0000004"), "Formato antigo não respondeu");
  // 5) only one, and it answers empty
  resp[1] = "{\"err\":\"Invalid debrid key\"}";
  conferirTexto("um vazio", buscarMotivo("tt0000005"),
                "Formato antigo respondeu: não tem este título");
  // 6) D5: the source ones turned off
  addons_alternar(2);
  conferirTexto("desligados", buscarMotivo("tt0000006"),
                "Os add-ons de fontes estão desligados");

  // ---- live channel: the second type name (issue #112)
  // 7) FrostView with no manifest read: "tv" answers 200 empty. Before, the second
  //    name only went out when the first did NOT answer, and the channel was left without a
  //    source with the addon having four. Now the empty list triggers it too.
  conferir("addon de canal entrou", addons_adicionar("Canal TV", "https://canal.test/manifest.json"), 1);
  respCanalTv = "{\"streams\":[]}";
  respCanalChannel = "{\"streams\":[{\"url\":\"https://x/axn.m3u8\"}]}";
  pedidosCanal[0] = 0;
  addons_definir_origem("https://canal.test");
  addons_buscar("cs:channel:axn", "tv");
  addons_definir_origem(NULL);
  while (addons_estado() == ADD_BUSCANDO) usleep(1000);
  conferir("tv vazio -> channel traz a fonte", addons_estado(), ADD_PRONTO);
  conferirTexto("ordem sem manifesto", pedidosCanal, "tv,channel,");
  // 8) With FrostView's manifest ("channel" catalog), "channel" goes
  //    first and alone: one trip per channel, not two.
  addons_manifesto_lido(3,
    "{\"id\":\"com.frostview\",\"name\":\"Canal TV\","
    "\"resources\":[\"catalog\",\"meta\",\"stream\"],\"types\":[\"channel\"],"
    "\"catalogs\":[{\"id\":\"froststream-channels\",\"type\":\"channel\",\"name\":\"Canais\"}]}");
  pedidosCanal[0] = 0;
  addons_definir_origem("https://canal.test");
  addons_buscar("cs:channel:globo", "tv");
  addons_definir_origem(NULL);
  while (addons_estado() == ADD_BUSCANDO) usleep(1000);
  conferir("channel declarado traz a fonte", addons_estado(), ADD_PRONTO);
  conferirTexto("ordem com manifesto", pedidosCanal, "channel,");
  // 9) Both names empty: the cause talks about CHANNEL, not about title.
  respCanalChannel = "{\"streams\":[]}";
  addons_definir_origem("https://canal.test");
  { static char m[200];
    addons_buscar("cs:channel:bleach", "tv");
    addons_definir_origem(NULL);
    while (addons_estado() == ADD_BUSCANDO) usleep(1000);
    if (!addons_motivo_vazio(m, sizeof m)) snprintf(m, sizeof m, "(sem causa)");
    conferirTexto("canal vazio", m, "Canal TV não tem fonte para este canal agora"); }
  // 10) A second name with no response does not erase the first's "answered empty".
  respCanalChannel = NULL;
  respCanalTv = "{\"streams\":[]}";
  addons_definir_origem("https://canal.test");
  { static char m[200];
    addons_buscar("cs:channel:sbt", "tv");
    addons_definir_origem(NULL);
    while (addons_estado() == ADD_BUSCANDO) usleep(1000);
    if (!addons_motivo_vazio(m, sizeof m)) snprintf(m, sizeof m, "(sem causa)");
    conferirTexto("channel mudo, tv vazio", m, "Canal TV não tem fonte para este canal agora"); }

  // The collection's source may be in the account's 18th addon. The old limit of
  // 16 discarded that addon before the probe learned the manifest id.
  AddonRemoto muitos[18] = {0};
  for (int i = 0; i < 18; i++) {
    snprintf(muitos[i].nome, sizeof muitos[i].nome, "Addon %d", i + 1);
    snprintf(muitos[i].url, sizeof muitos[i].url,
             "https://addon-%d.test/manifest.json", i + 1);
    muitos[i].ativo = 1;
  }
  conferir("lista da conta com 18 addons aplicada",
           addons_definir_lista(muitos, 18), 1);
  conferir("18o addon preservado", addons_n(), 18);
  conferirTexto("base do 18o addon", addons_base(17), "https://addon-18.test");
  addons_manifesto_lido(0,
    "{\"id\":\"app.xperience.11111111-1111-1111-1111-111111111111\","
    "\"name\":\"Xperience 1\",\"resources\":[\"catalog\"]}");
  addons_manifesto_lido(17,
    "{\"id\":\"app.xperience.22222222-2222-2222-2222-222222222222\","
    "\"name\":\"Xperience\",\"resources\":[\"catalog\"]}");
  conferirTexto("colecao resolve o addon do fim da lista",
    addons_base_por_id("app.xperience.22222222-2222-2222-2222-222222222222"),
    "https://addon-18.test");
  conferirTexto("outra instancia continua separada",
    addons_base_por_id("app.xperience.11111111-1111-1111-1111-111111111111"),
    "https://addon-1.test");

  // 16 providers return 20 subtitles each. The global list holds 256 and
  // distributes rounds: the last provider must also show up.
  addons_buscar_legendas("tt1234567", "movie");
  for (int espera = 0; espera < 3000 && !addons_legendas_prontas(); espera++) usleep(1000);
  conferir("legendas de multiplos provedores", addons_n_legendas(), LEG_MAX);
  { int viuUltimo = 0;
    for (int j = 0; j < addons_n_legendas(); j++) {
      const Legenda *l = addons_legenda(j);
      if (l && !strcmp(l->provedor, "Addon 17")) viuUltimo = 1;
    }
    conferir("ultimo provedor de legenda presente", viuUltimo, 1);
  }

  // Two AIOStreams configurations with the same name must be queried
  // and show up as separate providers in the source sheet.
  { AddonRemoto duas[2] = {0}, exportadas[2] = {0};
    for (int i = 0; i < 2; i++) {
      snprintf(duas[i].nome, sizeof duas[i].nome, "AIOStreams");
      snprintf(duas[i].url, sizeof duas[i].url, "https://%s.test/manifest.json",
               i ? "antigo" : "exemplo");
      duas[i].ativo = 1;
    }
    conferir("duas instancias aplicadas", addons_definir_lista(duas, 2), 1);
    for (int i = 0; i < 2; i++)
      addons_manifesto_lido(i,
        "{\"id\":\"com.aiostreams\",\"name\":\"AIOStreams\","
        "\"resources\":[\"stream\"]}");
    conferirTexto("primeira instancia", addons_nome(0), "AIOStreams (1)");
    conferirTexto("segunda instancia", addons_nome(1), "AIOStreams (2)");
    resp[0] = "{\"streams\":[{\"url\":\"https://x/1.mp4\"}]}";
    resp[1] = "{\"streams\":[{\"url\":\"https://x/2.mp4\"}]}";
    pedidosExemplo = pedidosAntigo = 0;
    addons_buscar("tt9999999", "movie");
    while (addons_estado() == ADD_BUSCANDO) usleep(1000);
    conferir("primeira consultada", pedidosExemplo > 0, 1);
    conferir("segunda consultada", pedidosAntigo > 0, 1);
    conferir("duas fontes publicadas", fontesPublicadas, 2);
    conferirTexto("fonte da primeira", nomesPublicados[0], "AIOStreams (1)");
    conferirTexto("fonte da segunda", nomesPublicados[1], "AIOStreams (2)");
    addons_exportar(exportadas, 2);
    conferirTexto("nome da conta preservado", exportadas[1].nome, "AIOStreams");
    // An installation may not have this title. It is still queried and the sheet
    // must be able to show it as an empty tab via the installed list.
    resp[1] = "{\"streams\":[]}";
    pedidosExemplo = pedidosAntigo = 0;
    addons_buscar("tt8888888", "movie");
    while (addons_estado() == ADD_BUSCANDO) usleep(1000);
    conferir("primeira ainda consultada", pedidosExemplo > 0, 1);
    conferir("segunda vazia ainda consultada", pedidosAntigo > 0, 1);
    conferir("uma fonte publicada", fontesPublicadas, 1);
    conferirTexto("segunda aba nomeada", addons_nome(1), "AIOStreams (2)");
  }

  // Long configurations, like Comet's, must not stop at byte 599.
  { AddonRemoto longo = {0}, exportado = {0};
    char pedido[ADD_REQUEST_URL_MAX];
    size_t inicio;
    snprintf(longo.nome, sizeof longo.nome, "Configurado");
    snprintf(longo.url, sizeof longo.url, "https://longo.test/");
    inicio = strlen(longo.url);
    memset(longo.url + inicio, 'a', 1100);
    snprintf(longo.url + inicio + 1100,
             sizeof longo.url - inicio - 1100, "/manifest.json?key=teste");
    longo.ativo = 1;
    conferir("URL longa aplicada", addons_definir_lista(&longo, 1), 1);
    conferir("URL longa preservada na fonte",
             addons_montar_url(0, "/stream/movie/tt1.json", pedido, sizeof pedido), 1);
    conferir("query preservada no recurso",
             strstr(pedido, "/stream/movie/tt1.json?key=teste") != NULL, 1);
    addons_exportar(&exportado, 1);
    conferirTexto("URL longa exportada", exportado.url, longo.url);
  }

  remove(caminho);
  rmdir(dir);
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("addonslista: ok\n");
  return 0;
}
