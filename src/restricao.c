#include "restricao.h"
#include "dados.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Labels are the Portuguese keys of the i18n table, translated where drawn.
const char *RESTRICAO_ROTULOS[RESTRICAO_N] = {
  "Sem limite", "Livre", "Até 10 anos", "Até 12 anos", "Até 14 anos", "Até 16 anos"
};
static const int IDADE_MAX[RESTRICAO_N] = { 99, 0, 10, 12, 14, 16 };

static int perfilAtual = 1, limite;

static void nomeArquivo(char *dst, size_t tam, int perfil) {
  snprintf(dst, tam, "restricao-p%d.txt", perfil > 0 ? perfil : 1);
}

void restricao_carregar(int perfil) {
  char nome[40];
  perfilAtual = perfil > 0 ? perfil : 1;
  nomeArquivo(nome, sizeof nome, perfilAtual);
  char *s = dados_ler(nome);
  limite = s ? atoi(s) : 0;
  if (limite < 0 || limite >= RESTRICAO_N) limite = 0;
  free(s);
}

int restricao_limite(void) { return limite; }

void restricao_definir(int indice) {
  char nome[40], buf[16];
  if (indice < 0 || indice >= RESTRICAO_N) indice = 0;
  limite = indice;
  nomeArquivo(nome, sizeof nome, perfilAtual);
  snprintf(buf, sizeof buf, "%d\n", limite);
  dados_gravar(nome, buf);
}

int restricao_idade(const char *cert) {
  char c[16];
  size_t n = 0;
  if (!cert) return -1;
  while (*cert == ' ') cert++;
  for (; *cert && n + 1 < sizeof c; cert++) c[n++] = (char)toupper((unsigned char)*cert);
  while (n && c[n-1] == ' ') n--;
  c[n] = 0;
  if (!n) return -1;
  // Named ratings: US film and TV, UK, Brazil.
  static const struct { const char *nome; int idade; } T[] = {
    { "G", 0 }, { "PG", 10 }, { "PG-13", 13 }, { "R", 17 }, { "NC-17", 18 },
    { "TV-Y", 0 }, { "TV-Y7", 7 }, { "TV-G", 0 }, { "TV-PG", 10 },
    { "TV-14", 14 }, { "TV-MA", 17 }, { "U", 0 }, { "12A", 12 },
    { "L", 0 }, { "AL", 0 }, { "LIVRE", 0 }, { "ER", 10 }, { "NR", -1 }, { "UNRATED", -1 },
  };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcmp(c, T[i].nome)) return T[i].idade;
  // Numeric ratings ("16", "FSK 12", "A14", "+18", "18+"): the first number.
  for (const char *p = c; *p; p++)
    if (isdigit((unsigned char)*p)) { int v = atoi(p); return v >= 0 && v <= 21 ? v : -1; }
  return -1;
}

int restricao_bloqueia(const char *cert) {
  int idade;
  if (!limite) return 0;
  idade = restricao_idade(cert);
  return idade >= 0 && idade > IDADE_MAX[limite];
}
