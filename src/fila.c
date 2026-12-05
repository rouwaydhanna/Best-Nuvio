#include "fila.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FilaItem itens[FILA_MAX];
static int n, perfilAtual = 1, maratona;

static void nome(char *dst, size_t tam) { snprintf(dst, tam, "fila-p%d.txt", perfilAtual); }

// One title per line: imdb \t tipo \t titulo. First line "maratona N".
static void gravar(void) {
  char arq[32];
  size_t cap = 64 + (size_t)n * sizeof(FilaItem), len = 0;
  char *buf = malloc(cap);
  if (!buf) return;
  len += (size_t)snprintf(buf + len, cap - len, "maratona %d\n", maratona);
  for (int i = 0; i < n; i++)
    len += (size_t)snprintf(buf + len, cap - len, "%s\t%s\t%s\n",
                            itens[i].imdb, itens[i].tipo, itens[i].titulo);
  nome(arq, sizeof arq);
  dados_gravar(arq, buf);
  free(buf);
}

static void copiar(char *dst, size_t tam, const char *s) {
  size_t k = 0;
  if (!s) s = "";
  for (; *s && k + 1 < tam; s++) dst[k++] = (*s == '\t' || *s == '\n' || *s == '\r') ? ' ' : *s;
  dst[k] = 0;
}

void fila_carregar(int perfil) {
  char arq[32], *s, *linha, *salva;
  perfilAtual = perfil > 0 ? perfil : 1;
  n = 0; maratona = 0;
  nome(arq, sizeof arq);
  s = dados_ler(arq);
  if (!s) return;
  for (linha = strtok_r(s, "\n", &salva); linha; linha = strtok_r(NULL, "\n", &salva)) {
    if (!strncmp(linha, "maratona ", 9)) { maratona = atoi(linha + 9) != 0; continue; }
    char *t1 = strchr(linha, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
    if (!t1 || !t2 || n >= FILA_MAX) continue;
    *t1 = 0; *t2 = 0;
    if (linha[0] != 't') continue;
    copiar(itens[n].imdb, sizeof itens[n].imdb, linha);
    copiar(itens[n].tipo, sizeof itens[n].tipo, t1 + 1);
    copiar(itens[n].titulo, sizeof itens[n].titulo, t2 + 1);
    n++;
  }
  free(s);
}

int fila_n(void) { return n; }
const FilaItem *fila_item(int i) { return i >= 0 && i < n ? &itens[i] : NULL; }

static int indice(const char *imdb) {
  if (!imdb || !imdb[0]) return -1;
  size_t k = strcspn(imdb, ":");
  for (int i = 0; i < n; i++)
    if (strlen(itens[i].imdb) == k && !strncmp(itens[i].imdb, imdb, k)) return i;
  return -1;
}
int fila_tem(const char *imdb) { return indice(imdb) >= 0; }

void fila_remover(const char *imdb) {
  int i = indice(imdb);
  if (i < 0) return;
  memmove(&itens[i], &itens[i + 1], (size_t)(n - i - 1) * sizeof *itens);
  n--;
  gravar();
}

int fila_alternar(const char *imdb, const char *tipo, const char *titulo) {
  if (!imdb || imdb[0] != 't') return 0;
  if (fila_tem(imdb)) { fila_remover(imdb); return 0; }
  if (n >= FILA_MAX) return 0;
  { char id[32]; size_t k = strcspn(imdb, ":");
    if (k >= sizeof id) k = sizeof id - 1;
    memcpy(id, imdb, k); id[k] = 0;
    copiar(itens[n].imdb, sizeof itens[n].imdb, id); }
  copiar(itens[n].tipo, sizeof itens[n].tipo, tipo);
  copiar(itens[n].titulo, sizeof itens[n].titulo, titulo);
  n++;
  gravar();
  return 1;
}

void fila_limpar(void) { n = 0; gravar(); }

const FilaItem *fila_proximo(const char *atual) {
  int pular = indice(atual);
  for (int i = 0; i < n; i++) if (i != pular) return &itens[i];
  return NULL;
}

int fila_maratona(void) { return maratona; }
void fila_definir_maratona(int ligado) { maratona = ligado != 0; gravar(); }
