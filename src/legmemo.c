#include "legmemo.h"
#include "dados.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LM_MAX 400
typedef struct {
  char chave[LEGMEMO_CHAVE]; int ms, ppm, origem;
  int np; int pIni[LEGMEMO_MAX_PECAS], pExtra[LEGMEMO_MAX_PECAS];   // ms
} LmItem;
static LmItem itens[LM_MAX];
static int n, perfilAtual = 1;

static void nome(char *dst, size_t tam) { snprintf(dst, tam, "legmemo-p%d.txt", perfilAtual); }

static unsigned long fnv(const char *s) {
  unsigned long h = 2166136261u;
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; h &= 0xffffffffu; }
  return h;
}

// Copies a part without whitespace or the separator; a long part becomes a
// short prefix plus its hash.
static void parte(char *dst, size_t tam, const char *s) {
  size_t k = 0, len = s ? strlen(s) : 0;
  if (len > 40) { snprintf(dst, tam, "#%08lx", fnv(s)); return; }
  for (; s && *s && k + 1 < tam; s++)
    if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r' && *s != '|') dst[k++] = *s;
  dst[k] = 0;
}

void legmemo_chave(char *dst, size_t tam, const char *titulo, const char *legenda,
                   const char *fonte) {
  char a[48], b[48], c[48];
  parte(a, sizeof a, titulo); parte(b, sizeof b, legenda); parte(c, sizeof c, fonte);
  snprintf(dst, tam, "%s|%s|%s", a, b, c);
}

void legmemo_carregar(int perfil) {
  char arq[32], *s, *linha, *salva;
  perfilAtual = perfil > 0 ? perfil : 1;
  n = 0;
  nome(arq, sizeof arq);
  if (!(s = dados_ler(arq))) return;
  for (linha = strtok_r(s, "\n", &salva); linha && n < LM_MAX; linha = strtok_r(NULL, "\n", &salva)) {
    int ms, ppm, origem, usado = 0;
    if (sscanf(linha, "%d %d %d %n", &ms, &ppm, &origem, &usado) != 3 || !usado) continue;
    // Pieces follow the key after a tab: "\tP ini:extra ini:extra" (ms).
    char *tab = strchr(linha + usado, '\t');
    if (tab) *tab++ = 0;
    if (!linha[usado] || strlen(linha + usado) >= LEGMEMO_CHAVE) continue;
    snprintf(itens[n].chave, sizeof itens[n].chave, "%s", linha + usado);
    itens[n].ms = ms; itens[n].ppm = ppm; itens[n].origem = origem ? 1 : 0;
    itens[n].np = 0;
    if (tab && tab[0] == 'P') {
      const char *q = tab + 1;
      int a, b, k;
      while (itens[n].np < LEGMEMO_MAX_PECAS && sscanf(q, " %d:%d%n", &a, &b, &k) == 2) {
        itens[n].pIni[itens[n].np] = a; itens[n].pExtra[itens[n].np] = b; itens[n].np++;
        q += k;
      }
    }
    n++;
  }
  free(s);
}

int legmemo_buscar(const char *chave, int *atrasoMs, double *escala, int *origem) {
  if (!chave || !*chave) return 0;
  for (int i = n - 1; i >= 0; i--)
    if (!strcmp(itens[i].chave, chave)) {
      if (atrasoMs) *atrasoMs = itens[i].ms;
      if (escala) *escala = 1.0 + itens[i].ppm / 1e6;
      if (origem) *origem = itens[i].origem;
      return 1;
    }
  return 0;
}

int legmemo_pecas(const char *chave, double *ini, double *extra) {
  if (!chave || !*chave) return 0;
  for (int i = n - 1; i >= 0; i--)
    if (!strcmp(itens[i].chave, chave)) {
      for (int k = 0; k < itens[i].np; k++) {
        if (ini) ini[k] = itens[i].pIni[k] / 1000.0;
        if (extra) extra[k] = itens[i].pExtra[k] / 1000.0;
      }
      return itens[i].np;
    }
  return 0;
}

void legmemo_guardar(const char *chave, int atrasoMs, double escala, int origem) {
  legmemo_guardar_pecas(chave, atrasoMs, escala, origem, 0, NULL, NULL);
}

void legmemo_guardar_pecas(const char *chave, int atrasoMs, double escala, int origem,
                           int np, const double *ini, const double *extra) {
  char arq[32];
  int i;
  if (!chave || !*chave || strlen(chave) >= LEGMEMO_CHAVE || strchr(chave, '\n')) return;
  if (!isfinite(escala) || escala <= 0) escala = 1.0;
  for (i = 0; i < n && strcmp(itens[i].chave, chave); i++) {}
  if (i == n) {
    if (n == LM_MAX) { memmove(&itens[0], &itens[1], (LM_MAX - 1) * sizeof *itens); n--; }
    i = n++;
  } else {
    LmItem tmp = itens[i];
    memmove(&itens[i], &itens[i + 1], (size_t)(n - i - 1) * sizeof *itens);
    i = n - 1; itens[i] = tmp;
  }
  snprintf(itens[i].chave, sizeof itens[i].chave, "%s", chave);
  itens[i].ms = atrasoMs;
  itens[i].ppm = (int)lround((escala - 1.0) * 1e6);
  itens[i].origem = origem ? 1 : 0;
  itens[i].np = 0;
  for (int k = 0; k < np && k < LEGMEMO_MAX_PECAS && ini && extra; k++) {
    if (!isfinite(ini[k]) || !isfinite(extra[k])) { itens[i].np = 0; break; }
    itens[i].pIni[k] = (int)lround(ini[k] * 1000.0);
    itens[i].pExtra[k] = (int)lround(extra[k] * 1000.0);
    itens[i].np = k + 1;
  }
  { size_t cap = (size_t)n * (LEGMEMO_CHAVE + 40 + LEGMEMO_MAX_PECAS * 26) + 1, len = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    buf[0] = 0;
    for (int k = 0; k < n; k++) {
      len += (size_t)snprintf(buf + len, cap - len, "%d %d %d %s", itens[k].ms,
                              itens[k].ppm, itens[k].origem, itens[k].chave);
      if (itens[k].np) {
        len += (size_t)snprintf(buf + len, cap - len, "\tP");
        for (int j = 0; j < itens[k].np; j++)
          len += (size_t)snprintf(buf + len, cap - len, " %d:%d", itens[k].pIni[j], itens[k].pExtra[j]);
      }
      len += (size_t)snprintf(buf + len, cap - len, "\n");
    }
    nome(arq, sizeof arq);
    dados_gravar(arq, buf);
    free(buf); }
}
