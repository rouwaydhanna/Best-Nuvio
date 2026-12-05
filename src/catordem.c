#include "catordem.h"
#include "js.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

// The web's DISABLE key (<base>_<tipo>_<catalogoId>_<nome>) does not fit in 192:
// the Xperience base alone has 367 characters. The hidden list stores both
// forms mixed, so it uses the size of the larger one.
#define CATORD_DESL 384

static char ordem[CATORD_MAX][CATORD_CHAVE];
static int  nOrdem;
static char ocultos[CATORD_MAX][CATORD_DESL];
static int  nOcultos;
static int  temOrdem;
static int  temConfiguracao;
static unsigned revisao;
static int  temNLanc, valNLanc, temSublinhado, valSublinhado;

// ---------------------------------------------------------------- leitura

// End of ONE array element. js_fim only knows how to walk over an object and array; the
// legacy form is an array of STRINGS, and without this js_prox never advanced —
// the legacy order would be read with a single item, silently.
static const char *fimElemento(const char *p) {
  if (*p == '"') {
    const char *q = p + 1;
    while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
    return *q ? q + 1 : q;
  }
  return js_fim(p);
}

static void minusculas(char *s) {
  for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static void addOrdem(const char *chave) {
  int i;
  if (!chave || !chave[0] || nOrdem >= CATORD_MAX) return;
  for (i = 0; i < nOrdem; i++) if (!strcmp(ordem[i], chave)) return;
  snprintf(ordem[nOrdem++], CATORD_CHAVE, "%s", chave);
}

static void addOculto(const char *chave) {
  int i;
  if (!chave || !chave[0] || nOcultos >= CATORD_MAX) return;
  for (i = 0; i < nOcultos; i++) if (!strcmp(ocultos[i], chave)) return;
  snprintf(ocultos[nOcultos++], CATORD_DESL, "%s", chave);
}

// the web's syncItemKey(): a collection becomes `collection_<id>`, a catalog becomes
// `<addonId>_<tipo>_<catalogoId>`. Without all three parts the item has NO
// identity and is discarded — matching by halves would put the wrong row in
// the place of the one the person chose.
static int chaveDoItem(const char *ini, const char *fim, char *dst, size_t tam) {
  char addon[96], tipo[32], cat[96], col[96], b[32];
  if (js_bruto(ini, fim, "is_collection", b, sizeof b) ||
      js_bruto(ini, fim, "isCollection", b, sizeof b)) {
    if (strstr(b, "true")) {
      col[0] = 0;
      if (!js_texto(ini, fim, "collection_id", col, sizeof col))
        js_texto(ini, fim, "collectionId", col, sizeof col);
      if (!col[0]) return 0;
      snprintf(dst, tam, "collection_%s", col);
      return 1;
    }
  }
  addon[0] = tipo[0] = cat[0] = 0;
  if (!js_texto(ini, fim, "addon_id", addon, sizeof addon))
    js_texto(ini, fim, "addonId", addon, sizeof addon);
  js_texto(ini, fim, "type", tipo, sizeof tipo);
  if (!js_texto(ini, fim, "catalog_id", cat, sizeof cat))
    js_texto(ini, fim, "catalogId", cat, sizeof cat);
  if (!addon[0] || !tipo[0] || !cat[0]) return 0;
  minusculas(tipo);
  snprintf(dst, tam, "%s_%s_%s", addon, tipo, cat);
  return 1;
}

// Modern format: `items: [{addon_id, type, catalog_id, enabled, order}]`.
// `order` rules, and not the position in the array — the web sorts by it before
// saving, but nothing guarantees the server returns it already sorted.
static int lerItens(const char *ini, const char *fim) {
  typedef struct { char chave[CATORD_CHAVE]; int ordem, ligado; } Ent;
  Ent v[CATORD_MAX];
  int nv = 0, i, j;
  const char *p = js_array(ini, fim, "items");
  if (!p) {
    // Xperience may save zero Home rows. `js_array` returns NULL
    // for [], but that is an empty selection, not the absence of configuration.
    char vazio[8];
    return js_bruto(ini, fim, "items", vazio, sizeof vazio) &&
           vazio[0] == '[' && vazio[1] == ']';
  }
  for (; p && nv < CATORD_MAX; p = js_prox(fimElemento(p))) {
    const char *f = fimElemento(p);
    char b[32];
    if (*p != '{') continue;
    if (!chaveDoItem(p, f, v[nv].chave, CATORD_CHAVE)) continue;
    v[nv].ordem  = (int)js_num(p, f, "order", nv);
    // `enabled !== false`: absent means ON. Treating absence as
    // off would hide every row the web never needed to mark.
    v[nv].ligado = !(js_bruto(p, f, "enabled", b, sizeof b) && strstr(b, "false"));
    nv++;
  }
  if (!nv) return 1;
  for (i = 1; i < nv; i++) {           // insercao: estavel e nv <= 64
    int k = i;
    while (k > 0 && v[k - 1].ordem > v[k].ordem) {
      Ent t = v[k - 1]; v[k - 1] = v[k]; v[k] = t; k--;
    }
  }
  for (j = 0; j < nv; j++) {
    addOrdem(v[j].chave);
    if (!v[j].ligado) addOculto(v[j].chave);
  }
  return 1;
}

// Legacy format: arrays of loose keys, under the FIRST name that exists.
// The five names are no invention: it is what `firstStringArrayFromRaw` looks for,
// in that order, because the blob changed its name three times in the web app's life.
static int lerLista(const char *ini, const char *fim, const char *const *nomes,
                    int nNomes, void (*add)(const char *)) {
  int i, achou = 0;
  for (i = 0; i < nNomes && !achou; i++) {
    const char *p = js_array(ini, fim, nomes[i]);
    char bruto[64];
    // Present but EMPTY also counts as an answer: js_array returns NULL
    // for `[]`, and without this check the reader would fall to the next name.
    if (!p && js_bruto(ini, fim, nomes[i], bruto, sizeof bruto) && bruto[0] == '[')
      return 1;
    if (!p) continue;
    achou = 1;
    for (; p; p = js_prox(fimElemento(p))) {
      char chave[CATORD_DESL];
      const char *f = fimElemento(p);
      size_t n;
      if (*p != '"') continue;
      n = (size_t)(f - p) - 2;
      if (n + 1 > sizeof chave) continue;
      memcpy(chave, p + 1, n);
      chave[n] = 0;
      add(chave);
    }
  }
  return achou;
}

// The settings object inside the response. The RPC returns `[{...}]`, the field
// may be called `settings_json` or `settingsJson`, and — as on the web — the row
// itself serves as the blob when neither of the two exists.
static const char *blobDe(const char *resposta, const char **fimOut) {
  const char *p = js_raiz_array(resposta);
  const char *obj = p ? p : resposta;
  const char *fim;
  if (!obj) return NULL;
  while (*obj && (unsigned char)*obj <= ' ') obj++;
  if (*obj != '{') return NULL;
  fim = js_fim(obj);
  { const char *nomes[2] = { "\"settings_json\"", "\"settingsJson\"" };
    int i;
    for (i = 0; i < 2; i++) {
      const char *k = strstr(obj, nomes[i] );
      if (!k || k >= fim) continue;
      k = strchr(k, ':');
      if (!k) continue;
      k++;
      while (*k && (unsigned char)*k <= ' ') k++;
      if (*k != '{') continue;   // a serialized string is not applied by halves
      *fimOut = js_fim(k);
      return k;
    }
  }
  *fimOut = fim;
  return obj;
}

int catordem_ler(const char *resposta) {
  char antesOrdem[CATORD_MAX][CATORD_CHAVE];
  char antesOcultos[CATORD_MAX][CATORD_DESL];
  int nAntesOrdem = nOrdem, nAntesOcultos = nOcultos;
  int tinhaConfiguracao = temConfiguracao, mudou = 0, i;
  const char *fim = NULL, *blob;
  static const char *NOMES_ORDEM[4] = {
    "catalog_order_keys", "home_catalog_order", "catalog_order", "order"
  };
  static const char *NOMES_OFF[5] = {
    "disabled_catalog_keys", "hidden_catalog_keys", "catalog_disabled_keys",
    "home_catalog_disabled", "disabled"
  };
  if (!resposta || !*resposta) { printf("[catordem] resposta vazia\n"); return 0; }
  blob = blobDe(resposta, &fim);
  // SAYS WHICH OF THE CASES IT IS. This point has already returned 0 silently once, and from
  // the outside "the home did not obey" was indistinguishable from "the server
  // does not have the function".
  //
  // And it separates `[]` from the rest: MEASURED on the real account, the RPC answers 200 with
  // an EMPTY array when nobody saved an order in that profile. That is the server
  // working and the account having no configuration — calling it an "unrecognizable blob"
  // would send people looking for a defect where there is none. The first 80 bytes are enough to
  // recognize the shape of the other responses without dumping the whole blob in the log
  // every sync cycle.
  if (!blob) {
    const char *q = resposta;
    while (*q && (unsigned char)*q <= ' ') q++;
    if (q[0] == '[' && q[1] == ']')
      printf("[catordem] a conta nao gravou ordem de catalogos neste perfil\n");
    else
      printf("[catordem] sem settings_json reconhecivel em: %.80s\n", resposta);
    return 0;
  }

  memcpy(antesOrdem, ordem, sizeof ordem);
  memcpy(antesOcultos, ocultos, sizeof ocultos);
  nOrdem = nOcultos = 0;

  if (!lerItens(blob, fim)) {
    int a = lerLista(blob, fim, NOMES_ORDEM, 4, addOrdem);
    int d = lerLista(blob, fim, NOMES_OFF, 5, addOculto);
    // Neither of the two formats answered: the account has no saved order. It is not an
    // EMPTY order — returning the local list to the start here would wipe the home.
    if (!a && !d) {
      printf("[catordem] a conta nao gravou ordem nem catalogos ocultos\n");
      memcpy(ordem, antesOrdem, sizeof ordem);
      memcpy(ocultos, antesOcultos, sizeof ocultos);
      nOrdem = nAntesOrdem;
      nOcultos = nAntesOcultos;
      return 0;
    }
  }
  temConfiguracao = 1;

  { char b[16];
    if (js_bruto(blob, fim, "hide_unreleased_content", b, sizeof b)) {
      temNLanc = 1; valNLanc = strstr(b, "true") != NULL;
    }
    if (js_bruto(blob, fim, "hide_catalog_underline", b, sizeof b)) {
      temSublinhado = 1; valSublinhado = strstr(b, "true") != NULL;
    } }

  if (nOrdem != nAntesOrdem || nOcultos != nAntesOcultos ||
      temConfiguracao != tinhaConfiguracao) mudou = 1;
  for (i = 0; !mudou && i < nOrdem; i++)
    if (strcmp(ordem[i], antesOrdem[i])) mudou = 1;
  for (i = 0; !mudou && i < nOcultos; i++)
    if (strcmp(ocultos[i], antesOcultos[i])) mudou = 1;
  temOrdem = nOrdem > 0 || nOcultos > 0;
  if (mudou) revisao++;
  // Prints ALSO when nothing changed, and says which of the two cases it is. An
  // account with no configured order and a read that failed gave the same line
  // (none), and "the home did not obey" could not be answered like that.
  if (mudou)
    printf("[catordem] %d na ordem da conta, %d desligadas\n", nOrdem, nOcultos);
  else if (!temOrdem)
    printf("[catordem] a conta nao tem ordem de catalogos gravada\n");
  return mudou;
}

// ---------------------------------------------------------------- consulta

int         catordem_tem_ordem(void) { return temOrdem; }
int         catordem_n(void)         { return nOrdem; }
const char *catordem_chave(int i)    { return (i >= 0 && i < nOrdem) ? ordem[i] : ""; }
int catordem_tem_configuracao(void) { return temConfiguracao; }
unsigned catordem_revisao(void) { return revisao; }

int catordem_selecionada(const char *chave) {
  int i;
  if (!chave || !chave[0] || catordem_oculta(chave, chave)) return 0;
  for (i = 0; i < nOrdem; i++)
    if (!strcmp(ordem[i], chave)) return 1;
  return 0;
}

int catordem_unir(const char *const *locais, int nLocais, int *saida, int max) {
  int n = 0, i, j;
  char usado[CATORD_MAX * 8];
  if (!locais || !saida || nLocais < 1) return 0;
  if (nLocais > (int)sizeof usado) nLocais = (int)sizeof usado;
  memset(usado, 0, (size_t)nLocais);
  for (i = 0; i < nOrdem; i++)
    for (j = 0; j < nLocais && n < max; j++)
      if (!usado[j] && locais[j] && !strcmp(locais[j], ordem[i])) {
        saida[n++] = j; usado[j] = 1; break;
      }
  // WHAT THE REMOTE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order it
  // already had. Without this loop, every catalog installed after the order had
  // been saved would vanish from the home on every sync.
  for (j = 0; j < nLocais && n < max; j++) if (!usado[j]) saida[n++] = j;
  return n;
}

int catordem_oculta(const char *chave, const char *chaveDesativar) {
  int i;
  for (i = 0; i < nOcultos; i++) {
    if (chave && chave[0] && !strcmp(ocultos[i], chave)) return 1;
    if (chaveDesativar && chaveDesativar[0] && !strcmp(ocultos[i], chaveDesativar)) return 1;
  }
  return 0;
}

int catordem_tem_ocultar_nao_lancados(void) { return temNLanc; }
int catordem_ocultar_nao_lancados(void)     { return valNLanc; }
int catordem_tem_ocultar_sublinhado(void)   { return temSublinhado; }
int catordem_ocultar_sublinhado(void)       { return valSublinhado; }

void catordem_esquecer(void) {
  nOrdem = nOcultos = 0;
  temOrdem = 0;
  temConfiguracao = 0;
  revisao++;
  temNLanc = valNLanc = temSublinhado = valSublinhado = 0;
  memset(ordem, 0, sizeof ordem);
  memset(ocultos, 0, sizeof ocultos);
}
