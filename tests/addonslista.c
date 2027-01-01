// Is what addons_load reads from addons.txt USABLE?
//
// This test exists because of a silent bug: reading the file filled name,
// base and the three capabilities and did NOT fill `ativo`. The addons array is
// static, starts zeroed, so every addon from the file was off — and
// off, in addons.c, means "not queried" for sources, subtitles and
// catalogs. It showed on screen; in the source search it didn't exist, without
// a log line saying why. It is the extreme form of the symptom in issue #83
// ("certain addons not showing").
//
// Only the reader: nothing here goes to the network.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "addons.h"
#include "source_cache.h"

// ---------------------------------------------------------------- duble
//
// THE REAL SOURCE SEARCH (addons_fetch -> thread -> addons_state), with the
// network and the parser swapped for doubles. What is checked is the SUMMARY the empty
// sources sheet uses to state the cause (B6/#107, D5): who was queried,
// who answered empty, who didn't answer.
//
// resp[0] is the body of exemplo.test, resp[1] that of antigo.test; NULL = no
// reply (net_download returns NULL on failure and on 4xx).
static const char *resp[2];
static int nDebridNewSearch;
static int requestsExample, requestsOld, sourcesPublished;
static char namesPublished[2][96];

// canal.test mimics FrostView TV as measured in #112: 200 {"streams":[]} for
// /stream/tv/ and the real list for /stream/channel/. `requestsChannel`
// keeps the type of each request, in order, to check which went first.
static const char *respChannelTv, *respChannelChannel;
static char requestsChannel[200];
char *net_download(const char *url, int s) {
  const char *r;
  (void)s;
  if (strstr(url, "/subtitles/") && strstr(url, "addon-")) {
    char text[4096];
    size_t used = 0;
    int id = 0;
    const char *p = strstr(url, "addon-");
    if (p) sscanf(p, "addon-%d", &id);
    used += (size_t)snprintf(text+used, sizeof text-used, "{\"subtitles\":[");
    for (int j = 0; j < 20; j++) {
      const char *field = j == 0 ? "\"subtitleFileName\":\"Teste.S01E01.srt\",\"movieReleaseName\":\"Teste.S01E01.WEB-DL\",\"fpsMilli\":23976" :
                          j == 1 ? "\"fileName\":\"Teste.S01E02.srt\"" :
                          j == 2 ? "\"name\":\"Teste.S01E03.srt\"" :
                          j == 3 ? "\"title\":\"Teste.S01E04.srt\"" :
                          j == 4 ? "\"movieReleaseName\":\"Teste.S01E05.WEB-DL\"" :
                          j == 5 ? "" : "\"subtitleFileName\":\"Teste.srt\"";
      used += (size_t)snprintf(text+used, sizeof text-used,
        "%s{\"lang\":\"pt-BR\",\"url\":\"https://legenda.test/%d/%d.srt\"%s%s}",
        j ? "," : "", id, j, *field ? "," : "", field);
    }
    snprintf(text+used, sizeof text-used, "]}");
    return strdup(text);
  }
  if (strstr(url, "canal.test")) {
    int tv = strstr(url, "/stream/tv/") != NULL;
    strncat(requestsChannel, tv ? "tv," : "channel,",
            sizeof requestsChannel - strlen(requestsChannel) - 1);
    r = tv ? respChannelTv : respChannelChannel;
    return r ? strdup(r) : NULL;
  }
  if (strstr(url, "exemplo.test")) requestsExample++;
  if (strstr(url, "antigo.test")) requestsOld++;
  r = strstr(url, "exemplo.test") ? resp[0]
    : strstr(url, "antigo.test")  ? resp[1] : NULL;
  return r ? strdup(r) : NULL;
}
// counts one "url" per source; enough to tell an empty list from a full one
int stream_extract(const char *json, const char *prov, Stream **out2) {
  int n = 0; const char *p = json;
  while ((p = strstr(p, "\"url\"")) != NULL) { n++; p += 5; }
  *out2 = n ? calloc((size_t)n, sizeof(Stream)) : NULL;
  for (int i = 0; i < n; i++)
    snprintf((*out2)[i].addonName, sizeof (*out2)[i].addonName, "%s", prov);
  if (n && strstr(json, "OBSOLETE CONFIGURATION"))
    snprintf((*out2)[0].description, sizeof (*out2)[0].description,
             "OBSOLETE CONFIGURATION");
  return n;
}
void stream_set_list(const Stream *l, int n) {
  sourcesPublished = n;
  memset(namesPublished, 0, sizeof namesPublished);
  for (int i = 0; l && i < n && i < 2; i++)
    snprintf(namesPublished[i], sizeof namesPublished[i], "%s", l[i].addonName);
}
int stream_set_found(const Stream *l, int n, int complete) {
  (void)complete; stream_set_list(l, n); return n; }
void debrid_set_episode(int t, int e) { (void)t; (void)e; }
void debrid_new_search(void) { nDebridNewSearch++; }
const char *i18n(const char *s) { return s; }
const char *lang_subtitle(void) { return "pt-BR"; }
const char *lang_subtitle2(void) { return "en"; }
int lang_match(const char *a, const char *b) { return !*b || !strcasecmp(a,b); }
int lang_subtitle_visible(const char *code) { (void)code; return 1; }
const char *lang_name(const char *s) { return s; }
const char *lang_group_code(const char *s) {return !strcasecmp(s,"pt-BR")?"pt-br":s;}
const char *net_url_public(const char *url, char *dst, unsigned size) {
  snprintf(dst, size, "%s", url ? url : ""); return dst; }
int net_refused(const char *url) { (void)url; return 0; }
void milestone(const char *s) { (void)s; }
int  source_cache_take(const char *id, const char *kind, Stream **l, int *n) {
  (void)id; (void)kind; *l = NULL; *n = 0; return FC_NOTHING; }
void source_cache_store(const char *id, const char *kind, const Stream *l, int n) {
  (void)id; (void)kind; (void)l; (void)n; }
void source_cache_yield(void) {}
void avail_yield(void) {}
void source_cache_advance(void) {}
int plugins_active(void) { return 0; }
// Whether a film is out matters only to "Hide bad sources", which is off here.
int settings_hide_bad_sources(void) { return 0; }
int source_home_copies(const Stream *l, int n, int enough) { (void)l; (void)n; return enough; }
int source_cams(const Stream *l, int n, int enough) { (void)l; (void)n; return enough; }
void home_release_ask(const char *imdb) { (void)imdb; }
int plugins_query(const char *id, const char *kind, Stream **out2) {
  (void)id; (void)kind; *out2 = NULL; return 0;
}

// One whole search, waiting for the thread to finish, and the sheet's sentence.
static const char *fetchReason(const char *id) {
  static char m[200];
  addons_fetch(id, "movie");
  while (addons_state() == ADD_FETCHING) usleep(1000);
  if (!addons_reason_empty(m, sizeof m)) snprintf(m, sizeof m, "(no cause)");
  return m;
}

static int failures;

static void check(const char *o_that, int got, int expected) {
  if (got == expected) return;
  printf("FAILED %s: got %d, expected %d\n", o_that, got, expected);
  failures++;
}

static void checkText(const char *o_that, const char *got, const char *expected) {
  if (!strcmp(got, expected)) return;
  printf("FAILED %s: got \"%s\", expected \"%s\"\n", o_that, got, expected);
  failures++;
}

int main(void) {
  char dir[] = "/tmp/nuvio-addonslista-XXXXXX";
  char path_str[600];
  FILE *f;
  int n;

  if (!mkdtemp(dir)) { printf("FAILED: no temporary directory\n"); return 1; }
  snprintf(path_str, sizeof path_str, "%s/addons.txt", dir);
  f = fopen(path_str, "w");
  if (!f) { printf("FAILED: no %s\n", path_str); return 1; }
  // One line per form the file accepts: with the three capability
  // columns, and without them (old format, where everything is 1 except subtitles).
  fprintf(f, "# comentario ignorado\n");
  fprintf(f, "So legenda\thttps://opensubtitles-v3.strem.io\t0\t0\t1\n");
  fprintf(f, "Fonte e catalogo\thttps://exemplo.test/manifest.json\t1\t1\t0\n");
  fprintf(f, "Formato antigo\thttps://antigo.test\n");
  fclose(f);

  n = addons_load(dir);
  check("addons lidos", n, 3);

  // WHAT THIS TEST GUARDS: all three start ON.
  check("ativo[0]", addons_active(0), 1);
  check("ativo[1]", addons_active(1), 1);
  check("ativo[2]", addons_active(2), 1);

  // And the capabilities still come from the columns, as before.
  check("source[0]",   addons_provides(0, ADD_STREAM),   0);
  check("subtitle[0]", addons_provides(0, ADD_SUBTITLE), 1);
  check("source[1]",   addons_provides(1, ADD_STREAM),   1);
  check("catalogo[1] (ativo e catalogo)", addons_has_catalog(1), 1);
  // Old format: source and catalog are 1, subtitle 0.
  check("source[2]",   addons_provides(2, ADD_STREAM),   1);
  check("subtitle[2]", addons_provides(2, ADD_SUBTITLE), 0);

  // The base comes out without "/manifest.json" — the same rule as baseNormalized.
  checkText("base[1]", addons_base(1), "https://exemplo.test");
  checkText("nome[1]", addons_name(1), "Fonte e catalogo");

  // ---- the cause of the empty sheet
  // 1) id 1504 (#107): all answered {"streams":[]}
  resp[0] = "{\"streams\":[]}"; resp[1] = "{\"streams\":[]}";
  checkText("all empty", fetchReason("tt0000001"),
                "2 add-ons answered: none has this title");
  check("debrid_nova_busca por busca", nDebridNewSearch, 1);
  // 2) one empty, one silent
  resp[1] = NULL;
  checkText("empty + silent", fetchReason("tt0000002"),
                "1 without this title · 1 didn't answer");
  // 3) one brought a source: the list isn't empty because of the addons
  resp[0] = "{\"streams\":[{\"url\":\"https://x/a.mp4\"}]}";
  check("with a source doesn't explain empty",
           strcmp(fetchReason("tt0000003"), "(no cause)"), 0);
  // An obsolete-configuration reply from the addon is not a playable link.
  resp[0] = "{\"streams\":[{\"url\":\"https://x/aviso.mp4\",\"description\":\"OBSOLETE CONFIGURATION\"}]}";
  resp[1] = "{\"streams\":[]}";
  checkText("aviso de configuracao", fetchReason("tt0000007"),
                "Reconfigure Fonte e catalogo on the add-on's website");
  resp[1] = NULL;
  // 4) only one queried, and it doesn't answer
  addons_toggle(1);                       // "Fonte e catalogo" desligado
  checkText("um mudo", fetchReason("tt0000004"), "Formato antigo didn't answer");
  // 5) only one, and it answers empty
  resp[1] = "{\"err\":\"Invalid debrid key\"}";
  checkText("one empty", fetchReason("tt0000005"),
                "Formato antigo answered: it doesn't have this title");
  // 6) D5: the source ones turned off
  addons_toggle(2);
  checkText("desligados", fetchReason("tt0000006"),
                "Source add-ons are turned off");

  // ---- canal ao vivo: o segundo nome de tipo (issue #112)
  // 7) FrostView without a manifest read: "tv" answers 200 empty. Before, the second
  //    name only went out when the first did NOT answer, and the channel had no
  //    source while the addon had four. Now the empty list triggers it too.
  check("addon de canal entrou", addons_add("Canal TV", "https://canal.test/manifest.json"), 1);
  respChannelTv = "{\"streams\":[]}";
  respChannelChannel = "{\"streams\":[{\"url\":\"https://x/axn.m3u8\"}]}";
  requestsChannel[0] = 0;
  addons_set_origin("https://canal.test");
  addons_fetch("cs:channel:axn", "tv");
  addons_set_origin(NULL);
  while (addons_state() == ADD_FETCHING) usleep(1000);
  check("tv empty -> channel brings the source", addons_state(), ADD_READY);
  checkText("order without manifest", requestsChannel, "tv,channel,");
  // 8) With FrostView's manifest (catalog "channel"), "channel" goes
  //    first and alone: one trip per channel, not two.
  addons_manifest_read(3,
    "{\"id\":\"com.frostview\",\"name\":\"Canal TV\","
    "\"resources\":[\"catalog\",\"meta\",\"stream\"],\"types\":[\"channel\"],"
    "\"catalogs\":[{\"id\":\"froststream-channels\",\"type\":\"channel\",\"name\":\"Canais\"}]}");
  requestsChannel[0] = 0;
  addons_set_origin("https://canal.test");
  addons_fetch("cs:channel:globo", "tv");
  addons_set_origin(NULL);
  while (addons_state() == ADD_FETCHING) usleep(1000);
  check("declared channel brings the source", addons_state(), ADD_READY);
  checkText("order with manifest", requestsChannel, "channel,");
  // 9) Both names empty: the cause talks about CHANNEL, not title.
  respChannelChannel = "{\"streams\":[]}";
  addons_set_origin("https://canal.test");
  { static char m[200];
    addons_fetch("cs:channel:bleach", "tv");
    addons_set_origin(NULL);
    while (addons_state() == ADD_FETCHING) usleep(1000);
    if (!addons_reason_empty(m, sizeof m)) snprintf(m, sizeof m, "(no cause)");
    checkText("empty channel", m, "Canal TV has no source for this channel right now"); }
  // 10) Second name without a reply doesn't erase the first one's "answered empty".
  respChannelChannel = NULL;
  respChannelTv = "{\"streams\":[]}";
  addons_set_origin("https://canal.test");
  { static char m[200];
    addons_fetch("cs:channel:sbt", "tv");
    addons_set_origin(NULL);
    while (addons_state() == ADD_FETCHING) usleep(1000);
    if (!addons_reason_empty(m, sizeof m)) snprintf(m, sizeof m, "(no cause)");
    checkText("silent channel, empty tv", m, "Canal TV has no source for this channel right now"); }

  // The collection's source may be in the account's 18th addon. The old limit of
  // 16 dropped that addon before the probe learned the manifest id.
  AddonRemote many[18] = {0};
  for (int i = 0; i < 18; i++) {
    snprintf(many[i].name_str, sizeof many[i].name_str, "Addon %d", i + 1);
    snprintf(many[i].url, sizeof many[i].url,
             "https://addon-%d.test/manifest.json", i + 1);
    many[i].active = 1;
  }
  check("account list with 18 addons applied",
           addons_set_list(many, 18), 1);
  check("18o addon preservado", addons_n(), 18);
  checkText("base do 18o addon", addons_base(17), "https://addon-18.test");
  addons_manifest_read(0,
    "{\"id\":\"app.xperience.11111111-1111-1111-1111-111111111111\","
    "\"name\":\"Xperience 1\",\"resources\":[\"catalog\"]}");
  addons_manifest_read(17,
    "{\"id\":\"app.xperience.22222222-2222-2222-2222-222222222222\","
    "\"name\":\"Xperience\",\"resources\":[\"catalog\"]}");
  checkText("collection resolves the addon at the end of the list",
    addons_base_by_id("app.xperience.22222222-2222-2222-2222-222222222222"),
    "https://addon-18.test");
  checkText("outra instancia continua separada",
    addons_base_by_id("app.xperience.11111111-1111-1111-1111-111111111111"),
    "https://addon-1.test");

  // All 20 results from each of the 16 subtitle providers must survive.
  addons_fetch_subtitles("tt1234567", "movie");
  for (int wait_ms = 0; wait_ms < 3000 && !addons_subtitles_ready(); wait_ms++) usleep(1000);
  check("legendas de multiplos provedores", addons_n_subtitles(), 16*20);
  { int sawLast = 0, sawName = 0, sawFps = 0, sawFallback = 0, sawNoName = 0;
    for (int j = 0; j < addons_n_subtitles(); j++) {
      const Subtitle *l = addons_subtitle(j);
      if (l && !strcmp(l->provider, "Addon 17")) sawLast = 1;
      if (l && strstr(l->url, "/2/0.srt")) {
        sawName = !strcmp(l->file, "Teste.S01E01.srt") &&
                  !strcmp(l->release, "Teste.S01E01.WEB-DL");
        sawFps = l->fps > 23.975 && l->fps < 23.977;
      }
      if (l && strstr(l->url, "/2/1.srt"))
        sawFallback = !strcmp(l->file, "Teste.S01E02.srt");
      if (l && strstr(l->url, "/2/5.srt")) sawNoName = !l->file[0];
    }
    check("last subtitle provider present", sawLast, 1);
    check("nome e release preservados", sawName, 1);
    check("fpsMilli convertido", sawFps, 1);
    check("fileName alternativo", sawFallback, 1);
    check("no name stays without a match", sawNoName, 1);
  }

  // Two AIOStreams configurations with the same name must be queried
  // and show as separate providers in the sources sheet.
  { AddonRemote two[2] = {0}, exported[2] = {0};
    for (int i = 0; i < 2; i++) {
      snprintf(two[i].name_str, sizeof two[i].name_str, "AIOStreams");
      snprintf(two[i].url, sizeof two[i].url, "https://%s.test/manifest.json",
               i ? "antigo" : "exemplo");
      two[i].active = 1;
    }
    check("duas instancias aplicadas", addons_set_list(two, 2), 1);
    for (int i = 0; i < 2; i++)
      addons_manifest_read(i,
        "{\"id\":\"com.aiostreams\",\"name\":\"AIOStreams\","
        "\"resources\":[\"stream\"]}");
    checkText("primeira instancia", addons_name(0), "AIOStreams (1)");
    checkText("segunda instancia", addons_name(1), "AIOStreams (2)");
    resp[0] = "{\"streams\":[{\"url\":\"https://x/1.mp4\"}]}";
    resp[1] = "{\"streams\":[{\"url\":\"https://x/2.mp4\"}]}";
    requestsExample = requestsOld = 0;
    addons_fetch("tt9999999", "movie");
    while (addons_state() == ADD_FETCHING) usleep(1000);
    check("primeira consultada", requestsExample > 0, 1);
    check("segunda consultada", requestsOld > 0, 1);
    check("duas fontes publicadas", sourcesPublished, 2);
    checkText("source of the first", namesPublished[0], "AIOStreams (1)");
    checkText("source of the second", namesPublished[1], "AIOStreams (2)");
    addons_export(exported, 2);
    checkText("account name kept", exported[1].name_str, "AIOStreams");
    // An installation may not have this title. It is still queried and the
    // sheet must be able to show it as an empty tab from the installed list.
    resp[1] = "{\"streams\":[]}";
    requestsExample = requestsOld = 0;
    addons_fetch("tt8888888", "movie");
    while (addons_state() == ADD_FETCHING) usleep(1000);
    check("first still queried", requestsExample > 0, 1);
    check("empty second still queried", requestsOld > 0, 1);
    check("one source published", sourcesPublished, 1);
    checkText("segunda aba nomeada", addons_name(1), "AIOStreams (2)");
  }

  // An add-on that describes only its own titles isn't asked about the others. The
  // first is what Torrentio's manifest says with a debrid key (2026-12-30).
  { AddonRemote three[4] = {0};
    const char *names[] = {"Torrentio TB", "Cinemeta", "AIOMetadata", "Old"};
    for (int i = 0; i < 4; i++) {
      snprintf(three[i].name_str, sizeof three[i].name_str, "%s", names[i]);
      snprintf(three[i].url, sizeof three[i].url, "https://meta%d.test/manifest.json", i);
      three[i].active = 1;
    }
    check("four add-ons", addons_set_list(three, 4), 1);
    addons_manifest_read(0, "{\"id\":\"com.stremio.torrentio.addon\",\"name\":\"Torrentio TB\",\"resources\":["
      "{\"name\":\"stream\",\"types\":[\"movie\",\"series\",\"anime\"],\"idPrefixes\":[\"tt\",\"kitsu\"]},"
      "{\"name\":\"meta\",\"types\":[\"other\"],\"idPrefixes\":[\"torbox\"]}],\"types\":[\"movie\",\"series\"]}");
    addons_manifest_read(1, "{\"id\":\"com.linvo.cinemeta\",\"name\":\"Cinemeta\",\"resources\":[\"catalog\",\"meta\"]}");
    addons_manifest_read(2, "{\"id\":\"aio-metadata\",\"name\":\"AIOMetadata\",\"resources\":[\"catalog\","
      "{\"name\":\"meta\",\"types\":[\"movie\", \"series\"],\"idPrefixes\":[\"tmdb:\", \"tt\"]}]}");
    addons_manifest_read(3, "{\"id\":\"old\",\"name\":\"Old\",\"resources\":[{\"name\":\"meta\",\"types\":[\"series\"]}]}");
    check("Torrentio still declares it", addons_has_meta(0), 1);
    check("Torrentio isn't asked about a show", addons_meta_takes(0, "series", "tt1442437"), 0);
    check("nor about a film", addons_meta_takes(0, "movie", "tt0107048"), 0);
    check("but about its own", addons_meta_takes(0, "other", "torbox:123"), 1);
    check("the short form takes all", addons_meta_takes(1, "series", "tt1442437"), 1);
    check("a start that fits", addons_meta_takes(2, "series", "tt1442437"), 1);
    check("the other start", addons_meta_takes(2, "movie", "tmdb:693134"), 1);
    check("neither start", addons_meta_takes(2, "movie", "kitsu:1"), 0);
    check("no starts given", addons_meta_takes(3, "series", "kitsu:1"), 1);
    check("not its kind", addons_meta_takes(3, "movie", "tt0107048"), 0);
    check("no id", addons_meta_takes(1, "series", ""), 0);
  }

  // Long configurations, like Comet's, must not stop at byte 599.
  { AddonRemote long_ = {0}, exported2 = {0};
    char request[ADD_REQUEST_URL_MAX];
    size_t start;
    snprintf(long_.name_str, sizeof long_.name_str, "Configurado");
    snprintf(long_.url, sizeof long_.url, "https://longo.test/");
    start = strlen(long_.url);
    memset(long_.url + start, 'a', 1100);
    snprintf(long_.url + start + 1100,
             sizeof long_.url - start - 1100, "/manifest.json?key=teste");
    long_.active = 1;
    check("URL longa aplicada", addons_set_list(&long_, 1), 1);
    check("long URL kept in the source",
             addons_build_url(0, "/stream/movie/tt1.json", request, sizeof request), 1);
    check("query preservada no recurso",
             strstr(request, "/stream/movie/tt1.json?key=teste") != NULL, 1);
    addons_export(&exported2, 1);
    checkText("URL longa exportada", exported2.url, long_.url);
  }

  remove(path_str);
  rmdir(dir);
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("addonslista: ok\n");
  return 0;
}
