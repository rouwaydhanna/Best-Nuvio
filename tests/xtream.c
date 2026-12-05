// Xtream (src/xtream.c): registration, channel list and URL, no network and no disk.
//
// rede_baixar and dados_* are DOUBLES: the list comes from a canned body in the
// format Xtream Codes panels emit (category_id sometimes "5" sometimes 5,
// stream_id a number), and the registration lives in an in-memory buffer.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include "xtream.h"

// --- dubles ----------------------------------------------------------------
static char disco[2048]; static int temDisco;
char *dados_ler(const char *nome) { (void)nome; return temDisco ? strdup(disco) : NULL; }
int dados_gravar(const char *nome, const char *c) { (void)nome; snprintf(disco, sizeof disco, "%s", c); temDisco = 1; return 1; }
int dados_apagar(const char *nome) { (void)nome; temDisco = 0; disco[0] = 0; return 1; }
int perfis_ativo(void) { return 1; }

static const char *respCats =
  "[{\"category_id\":\"5\",\"category_name\":\"Esportes\",\"parent_id\":0},"
  " {\"category_id\":7,\"category_name\":\"Not\\u00edcias\",\"parent_id\":0}]";
static const char *respStreams =
  "[{\"num\":1,\"name\":\"ESPN HD\",\"stream_type\":\"live\",\"stream_id\":101,"
  "  \"stream_icon\":\"http://x/espn.png\",\"epg_channel_id\":\"espn.br\",\"category_id\":\"5\"},"
  " {\"num\":2,\"name\":\"CNN\",\"stream_id\":\"202\",\"stream_icon\":\"\",\"category_id\":7},"
  " {\"num\":3,\"name\":\"\",\"stream_id\":303,\"category_id\":\"5\"},"
  " {\"num\":4,\"name\":\"Sem categoria\",\"stream_id\":404}]";
static const char *respAuth0 = "{\"user_info\":{\"auth\":0,\"status\":\"Disabled\"}}";
static int recusar, mudo;
static char ultimaUrl[1200];      // the PANEL's url (proxy undone)
static char ultimaPedida[4000];   // the address the network actually received
static char ultimoCorpo[1200];    // the POST body to the proxy (Tizen)
static int ultimoPost;
// Tizen test build (-DNV_XTREAM_PROXY_TESTE): the call arrives as
// POST <NV_REC_URL>/v1/xtream with the panel's raw url in the body.
static char *responder(const char *url);
char *rede_baixar(const char *url, int segundos) {
  (void)segundos;
  ultimoPost = 0;
  snprintf(ultimaPedida, sizeof ultimaPedida, "%s", url);
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", url);
  return responder(url);
}
char *rede_postar_st(const char *url, int segundos, const char *const *cab,
                     const char *corpo, int *status) {
  (void)segundos;
  ultimoPost = 1;
  assert(cab && !strcmp(cab[0], "Content-Type: text/plain"));
  snprintf(ultimaPedida, sizeof ultimaPedida, "%s", url);
  snprintf(ultimoCorpo, sizeof ultimoCorpo, "%s", corpo);
  snprintf(ultimaUrl, sizeof ultimaUrl, "%s", corpo);
  if (status) *status = mudo ? 504 : 200;
  if (mudo) return strdup("{\"erro\":\"painel nao respondeu no prazo\"}");
  return responder(corpo);
}
static char *responder(const char *url) {
  (void)url;
  if (mudo) return NULL;
  if (recusar) return strdup(respAuth0);
  if (strstr(ultimaUrl, "action=get_live_categories")) return strdup(respCats);
  if (strstr(ultimaUrl, "action=get_live_streams")) return strdup(respStreams);
  return NULL;
}

int main(void) {
  XtreamCanal c[16];
  char url[600];
  int n;

  assert(!xtream_configurado());
  assert(xtream_canais(c, 16) == 0);          // no registration: nothing, no network

  xtream_definir_servidor(" http://meu.servidor.tv:8080/ ");
  xtream_definir_usuario("joao@x");
  xtream_definir_senha("s&nha 1");
  assert(xtream_configurado());
  assert(!strcmp(xtream_servidor_curto(), "meu.servidor.tv:8080"));
  assert(!strcmp(xtream_usuario(), "joao@x"));
  assert(strstr(xtream_senha_mascarada(), "\xe2\x80\xa2") && !strstr(xtream_senha_mascarada(), "nha"));
  // Reload from "disk": what was saved is what comes back.
  assert(strstr(disco, "servidor\thttp://meu.servidor.tv:8080\n"));
  assert(strstr(disco, "# CREDENCIAL"));
  puts("ok  cadastro: normaliza, mascara, grava com aviso");

  n = xtream_canais(c, 16);
  assert(n == 3);                              // the one with an empty name is left out
  assert(xtream_ultima_falha() == XT_OK);
  assert(!strcmp(c[0].id, "xtream:101") && !strcmp(c[0].nome, "ESPN HD"));
  assert(!strcmp(c[0].categoria, "Esportes") && !strcmp(c[0].epgId, "espn.br"));
  printf("  c[1]: id=%s cat=%s\n", c[1].id, c[1].categoria);
  assert(!strcmp(c[1].id, "xtream:202") && !strcmp(c[1].categoria, "Not\xc3\xad" "cias"));
  assert(!strcmp(c[2].id, "xtream:404") && !strcmp(c[2].categoria, "Outros"));
  assert(strstr(ultimaUrl, "username=joao%40x&password=s%26nha%201&action=get_live_streams"));
  puts("ok  canais: id numero ou texto, categoria por id, sem categoria = Outros");
#ifdef NV_XTREAM_PROXY_TESTE
  // Tizen: an http panel goes through the worker, with the WHOLE url escaped in
  // a single parameter (the & in the password can't become another worker parameter).
  // Tizen: an http panel goes through the worker, with the url in the BODY and the
  // entry address with nothing from the person (what the platform logs).
  assert(ultimoPost && !strcmp(ultimaPedida, "https://rec.teste/v1/xtream"));
  assert(!strcmp(ultimoCorpo, "http://meu.servidor.tv:8080/player_api.php?username=joao%40x&password=s%26nha%201&action=get_live_streams"));
  puts("ok  tizen: lista http por POST NV_REC_URL/v1/xtream, url no corpo");
#else
  assert(!ultimoPost && !strncmp(ultimaPedida, "http://meu.servidor.tv:8080/player_api.php?", 43));
  puts("ok  lg: lista direto no painel");
#endif

  assert(xtream_e_id("xtream:101") && !xtream_e_id("stalker:1") && !xtream_e_id(NULL));
  assert(xtream_url("xtream:101", url, sizeof url));
  assert(!strcmp(url, "http://meu.servidor.tv:8080/live/joao%40x/s%26nha%201/101.m3u8"));
  assert(!xtream_url("tt123", url, sizeof url));
  puts("ok  url: servidor/live/usuario/senha/id.m3u8, com escape");

  recusar = 1;
  assert(xtream_canais(c, 16) == 0);           // auth 0 nao vira lista
  assert(xtream_ultima_falha() == XT_RECUSOU);
  recusar = 0;
  puts("ok  credencial recusada: zero canais, sem lixo");

  // #112: a server that doesn't respond (the "falhou em http://..." from record
  // 1647) is distinct from a refused credential, and the next good response clears it.
  mudo = 1;
  assert(xtream_canais(c, 16) == 0);
  assert(xtream_ultima_falha() == XT_SEM_RESPOSTA);
  mudo = 0;
  assert(xtream_canais(c, 16) == 3 && xtream_ultima_falha() == XT_OK);
  puts("ok  falha da lista: sem resposta, recusada e recuperada sao distintas");

  xtream_esquecer();
  assert(!xtream_configurado() && !temDisco);
  assert(!xtream_url("xtream:101", url, sizeof url));
  puts("ok  esquecer: apaga o arquivo e a URL deixa de existir");

  xtream_definir_servidor("https://seguro.tv");
  assert(!strcmp(xtream_servidor_curto(), "seguro.tv"));
  assert(strstr(disco, "servidor\thttps://seguro.tv\n"));
  puts("ok  https preservado quando digitado");
  // https doesn't have the block: it goes straight on both targets, with no third party in between.
  xtream_definir_usuario("u"); xtream_definir_senha("p");
  assert(xtream_canais(c, 16) == 3);
  assert(!ultimoPost && !strncmp(ultimaPedida, "https://seguro.tv/player_api.php?username=u&password=p&action=", 62));
  // The video never goes through the proxy: it is the panel's url, which goes to AVPlay.
  assert(xtream_url("xtream:9", url, sizeof url) && !strcmp(url, "https://seguro.tv/live/u/p/9.m3u8"));
  xtream_definir_servidor("http://meu.servidor.tv:8080");
  assert(xtream_url("xtream:9", url, sizeof url) && !strcmp(url, "http://meu.servidor.tv:8080/live/u/p/9.m3u8"));
  puts("ok  https direto; url de video sempre direta");
  puts("xtream: tudo ok");
  return 0;
}
