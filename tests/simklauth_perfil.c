// THE SIMKL LINK IS PER PROFILE, like Trakt's (see traktauth_perfil.c).
//
// simkl.txt used to be one per device: profile 2 read profile 1's Simkl lists
// and "continue". Here: the old file becomes profile 1's and only its, the
// switch leaves no token behind, authorizing on 2 writes only 2's, logging out
// erases all of them. Disk and network are in-memory doubles; fake tokens.
#include "simklauth.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ARQ_MAX 32
static struct { char nome[48]; char *conteudo; } arqs[ARQ_MAX];
static pthread_mutex_t travaArq = PTHREAD_MUTEX_INITIALIZER;
static int achar(const char *nome) {
  int i;
  for (i = 0; i < ARQ_MAX; i++) if (arqs[i].conteudo && !strcmp(arqs[i].nome, nome)) return i;
  return -1;
}
char *dados_ler(const char *nome) {
  char *r = NULL; int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i >= 0) r = strdup(arqs[i].conteudo);
  pthread_mutex_unlock(&travaArq);
  return r;
}
int dados_gravar(const char *nome, const char *c) {
  int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i < 0) for (i = 0; i < ARQ_MAX && arqs[i].conteudo; i++) { }
  assert(i < ARQ_MAX);
  free(arqs[i].conteudo);
  snprintf(arqs[i].nome, sizeof arqs[i].nome, "%s", nome);
  arqs[i].conteudo = strdup(c);
  pthread_mutex_unlock(&travaArq);
  return 1;
}
int dados_apagar(const char *nome) {
  int i;
  pthread_mutex_lock(&travaArq);
  i = achar(nome);
  if (i >= 0) { free(arqs[i].conteudo); arqs[i].conteudo = NULL; }
  pthread_mutex_unlock(&travaArq);
  return i >= 0;
}
static int existe(const char *n) { char *b = dados_ler(n); free(b); return b != NULL; }
static int contem(const char *n, const char *t) {
  char *b = dados_ler(n); int s = b && strstr(b, t); free(b); return s;
}

const char *nuvem_simkl_cliente(void) { return "cliente-teste"; }
const char *nuvem_simkl_app(void)     { return "nuvio"; }
void nuvem_url_escapar(const char *v, char *d, unsigned t) { snprintf(d, t, "%s", v); }
int  sync_empurrar_credencial(const char *p, const char *j) { (void)p; (void)j; return 0; }
const char *i18n(const char *s) { return s; }
static int polls;
char *rede_postar_st(const char *url, int seg, const char *const *cab,
                     const char *corpo, int *st) {
  (void)seg;
  assert(cab && cab[1] && strstr(cab[1], "application/x-www-form-urlencoded"));
  assert(strstr(corpo, "client_id=cliente-teste"));
  if (strstr(url, "/oauth2/device")) {
    assert(strstr(corpo, "media%3Aread+media%3Awrite"));
    *st = 200;
    return strdup("{\"device_code\":\"SEGREDO-DEVICE\",\"user_code\":\"PIN1-23AB\","
                  "\"verification_uri_complete\":\"https://simkl.com/pin?user_code=PIN1-23AB\","
                  "\"expires_in\":900,\"interval\":5}");
  }
  assert(strstr(url, "/oauth2/token"));
  if (strstr(corpo, "grant_type=refresh_token")) {
    assert(strstr(corpo, "refresh_token=simkl_rt_TEST_P2"));
    *st = 200;
    return strdup("{\"access_token\":\"simkl_at_RENOVADO\","
                  "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_in\":604800}");
  }
  assert(strstr(corpo, "device_code=SEGREDO-DEVICE"));
  if (!polls++) {
    *st = 400;
    return strdup("{\"error\":\"authorization_pending\"}");
  }
  *st = 200;
  return strdup("{\"access_token\":\"simkl_at_TEST_P2\","
                "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_in\":604800}");
}

static unsigned relogio = 1000;
static int rodaAte(int (*c)(void), int ms) {
  int t;
  for (t = 0; t < ms; t += 5) {
    relogio += 5000;   // the Simkl poll is 5 s; the clock moves by it
    simklauth_passo(relogio);
    if (c()) return 1;
    usleep(5000);
  }
  return c();
}
static int ligadoP2(void) { return contem("simkl-p2.txt", "simkl_at_TEST_P2"); }
static int renovadoP2(void) { return contem("simkl-p2.txt", "simkl_at_RENOVADO"); }

int main(void) {
  simklauth_esquecer();
  dados_gravar("simkl.txt", "SIMKL-FALSO-P1\n");
  assert(simklauth_carregar_perfil(2) == 0);
  assert(!existe("simkl.txt") && contem("simkl-p1.txt", "SIMKL-FALSO-P1"));
  assert(!existe("simkl-p2.txt") && !simklauth_token()[0]);
  printf("ok  simkl.txt antigo migra para o perfil 1 e o 2 nao herda\n");

  assert(simklauth_trocar_perfil(1) == 1);
  assert(!strcmp(simklauth_token(), "SIMKL-FALSO-P1") && simklauth_estado() == SMK_LIGADO);
  assert(simklauth_trocar_perfil(1) == 0);
  assert(simklauth_trocar_perfil(2) == 1);
  assert(!simklauth_token()[0] && simklauth_estado() == SMK_PARADO);
  printf("ok  troca de perfil leva e traz o vinculo de cada um\n");

  simklauth_comecar();
  assert(rodaAte(ligadoP2, 3000));
  assert(!strcmp(simklauth_token(), "simkl_at_TEST_P2"));
  assert(contem("simkl-p2.txt", "simkl_rt_TEST_P2"));
  assert(contem("simkl-p1.txt", "SIMKL-FALSO-P1"));
  assert(simklauth_trocar_perfil(1) == 1 && !strcmp(simklauth_token(), "SIMKL-FALSO-P1"));
  printf("ok  autorizar no perfil 2 grava so simkl-p2.txt\n");

  dados_gravar("simkl-p2.txt", "{\"access_token\":\"simkl_at_VENCIDO\","
              "\"refresh_token\":\"simkl_rt_TEST_P2\",\"expires_at\":1}");
  simklauth_carregar_perfil(2);
  assert(rodaAte(renovadoP2, 1000));
  assert(!strcmp(simklauth_token(), "simkl_at_RENOVADO"));
  printf("ok  token V2 vencido e renovado e salvo no perfil certo\n");

  simklauth_esquecer();
  assert(!existe("simkl-p1.txt") && !existe("simkl-p2.txt") && !simklauth_token()[0]);
  printf("ok  sair apaga o vinculo de todos os perfis\n");
  printf("simklauth_perfil: tudo ok\n");
  return 0;
}
