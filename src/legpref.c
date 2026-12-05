#include "legpref.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LP_MAX 300
typedef struct { char imdb[24]; char idioma[16]; } LpItem;
static LpItem itens[LP_MAX];
static int n, perfilAtual = 1;

static void nome(char *dst, size_t tam) { snprintf(dst, tam, "legpref-p%d.txt", perfilAtual); }
static void base(const char *imdb, char *dst, size_t tam) {
  size_t k = imdb ? strcspn(imdb, ":") : 0;
  if (k >= tam) k = tam - 1;
  if (k) memcpy(dst, imdb, k);
  dst[k] = 0;
}

void legpref_carregar(int perfil) {
  char arq[32], *s, *linha, *salva;
  perfilAtual = perfil > 0 ? perfil : 1;
  n = 0;
  nome(arq, sizeof arq);
  if (!(s = dados_ler(arq))) return;
  for (linha = strtok_r(s, "\n", &salva); linha && n < LP_MAX; linha = strtok_r(NULL, "\n", &salva)) {
    char *t = strchr(linha, '\t');
    if (!t || linha[0] != 't') continue;
    *t = 0;
    snprintf(itens[n].imdb, sizeof itens[n].imdb, "%s", linha);
    snprintf(itens[n].idioma, sizeof itens[n].idioma, "%s", t + 1);
    n++;
  }
  free(s);
}

const char *legpref_do_titulo(const char *imdb) {
  char id[24];
  base(imdb, id, sizeof id);
  if (!id[0]) return NULL;
  for (int i = 0; i < n; i++) if (!strcmp(itens[i].imdb, id)) return itens[i].idioma;
  return NULL;
}

void legpref_guardar(const char *imdb, const char *idioma) {
  char id[24], arq[32];
  int i;
  base(imdb, id, sizeof id);
  if (id[0] != 't' || !idioma || !idioma[0]) return;
  for (i = 0; i < n && strcmp(itens[i].imdb, id); i++) {}
  if (i == n) {
    // Full: the oldest choice makes room (the list is kept oldest first).
    if (n == LP_MAX) { memmove(&itens[0], &itens[1], (LP_MAX - 1) * sizeof *itens); n--; }
    i = n++;
  } else {
    // Most recent last, so a full list drops what has not been touched longest.
    LpItem tmp = itens[i];
    memmove(&itens[i], &itens[i + 1], (size_t)(n - i - 1) * sizeof *itens);
    i = n - 1; itens[i] = tmp;
  }
  snprintf(itens[i].imdb, sizeof itens[i].imdb, "%s", id);
  snprintf(itens[i].idioma, sizeof itens[i].idioma, "%s", idioma);
  { size_t cap = (size_t)n * 48 + 1, len = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    buf[0] = 0;
    for (int k = 0; k < n; k++)
      len += (size_t)snprintf(buf + len, cap - len, "%s\t%s\n", itens[k].imdb, itens[k].idioma);
    nome(arq, sizeof arq);
    dados_gravar(arq, buf);
    free(buf); }
}
