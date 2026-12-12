#include "cat_order.h"
#include "js.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

// The web's DISABLE key (<base>_<tipo>_<catalogoId>_<nome>) does not fit in 192:
// the Xperience base alone has 367 characters. The hidden list stores both
// forms mixed, so it uses the size of the larger one.
#define CAT_ORDER_DESL 384

static char order[CAT_ORDER_MAX][CAT_ORDER_KEY];
static int  nOrder;
static char hidden[CAT_ORDER_MAX][CAT_ORDER_DESL];
static int  nHidden;
static int  hasOrder;
static int  hasConfig;
static unsigned revision;
static int  hasNLanc, valNLanc, hasUnderline, valUnderline;

// ---------------------------------------------------------------- leitura

// End of ONE array element. js_end only knows how to walk over an object and array; the
// legacy form is an array of STRINGS, and without this js_next never advanced —
// the legacy order would be read with a single item, silently.
static const char *endElement(const char *p) {
  if (*p == '"') {
    const char *q = p + 1;
    while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
    return *q ? q + 1 : q;
  }
  return js_end(p);
}

static void lowercase(char *s) {
  for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static void addOrder(const char *key2) {
  int i;
  if (!key2 || !key2[0] || nOrder >= CAT_ORDER_MAX) return;
  for (i = 0; i < nOrder; i++) if (!strcmp(order[i], key2)) return;
  snprintf(order[nOrder++], CAT_ORDER_KEY, "%s", key2);
}

static void addHidden(const char *key2) {
  int i;
  if (!key2 || !key2[0] || nHidden >= CAT_ORDER_MAX) return;
  for (i = 0; i < nHidden; i++) if (!strcmp(hidden[i], key2)) return;
  snprintf(hidden[nHidden++], CAT_ORDER_DESL, "%s", key2);
}

// the web's syncItemKey(): a collection becomes `collection_<id>`, a catalog becomes
// `<addonId>_<tipo>_<catalogoId>`. Without all three parts the item has NO
// identity and is discarded — matching by halves would put the wrong row in
// the place of the one the person chose.
static int keyOfItem(const char *ini, const char *end_pos, char *dst, size_t size) {
  char addon[96], kind[32], cat[96], col[96], b[32];
  if (js_raw(ini, end_pos, "is_collection", b, sizeof b) ||
      js_raw(ini, end_pos, "isCollection", b, sizeof b)) {
    if (strstr(b, "true")) {
      col[0] = 0;
      if (!js_text(ini, end_pos, "collection_id", col, sizeof col))
        js_text(ini, end_pos, "collectionId", col, sizeof col);
      if (!col[0]) return 0;
      snprintf(dst, size, "collection_%s", col);
      return 1;
    }
  }
  addon[0] = kind[0] = cat[0] = 0;
  if (!js_text(ini, end_pos, "addon_id", addon, sizeof addon))
    js_text(ini, end_pos, "addonId", addon, sizeof addon);
  js_text(ini, end_pos, "type", kind, sizeof kind);
  if (!js_text(ini, end_pos, "catalog_id", cat, sizeof cat))
    js_text(ini, end_pos, "catalogId", cat, sizeof cat);
  if (!addon[0] || !kind[0] || !cat[0]) return 0;
  lowercase(kind);
  snprintf(dst, size, "%s_%s_%s", addon, kind, cat);
  return 1;
}

// Modern format: `items: [{addon_id, type, catalog_id, enabled, order}]`.
// `order` rules, and not the position in the array — the web sorts by it before
// saving, but nothing guarantees the server returns it already sorted.
static int readItems(const char *ini, const char *end_pos) {
  typedef struct { char key2[CAT_ORDER_KEY]; int order, on; } Ent;
  Ent v[CAT_ORDER_MAX];
  int nv = 0, i, j;
  const char *p = js_array(ini, end_pos, "items");
  if (!p) {
    // Xperience may save zero Home rows. `js_array` returns NULL
    // for [], but that is an empty selection, not the absence of configuration.
    char empty[8];
    return js_raw(ini, end_pos, "items", empty, sizeof empty) &&
           empty[0] == '[' && empty[1] == ']';
  }
  for (; p && nv < CAT_ORDER_MAX; p = js_next(endElement(p))) {
    const char *f = endElement(p);
    char b[32];
    if (*p != '{') continue;
    if (!keyOfItem(p, f, v[nv].key2, CAT_ORDER_KEY)) continue;
    v[nv].order  = (int)js_num(p, f, "order", nv);
    // `enabled !== false`: absent means ON. Treating absence as
    // off would hide every row the web never needed to mark.
    v[nv].on = !(js_raw(p, f, "enabled", b, sizeof b) && strstr(b, "false"));
    nv++;
  }
  if (!nv) return 1;
  for (i = 1; i < nv; i++) {           // insercao: estavel e nv <= 64
    int k = i;
    while (k > 0 && v[k - 1].order > v[k].order) {
      Ent t = v[k - 1]; v[k - 1] = v[k]; v[k] = t; k--;
    }
  }
  for (j = 0; j < nv; j++) {
    addOrder(v[j].key2);
    if (!v[j].on) addHidden(v[j].key2);
  }
  return 1;
}

// Legacy format: arrays of loose keys, under the FIRST name that exists.
// The five names are no invention: it is what `firstStringArrayFromRaw` looks for,
// in that order, because the blob changed its name three times in the web app's life.
static int readList(const char *ini, const char *end_pos, const char *const *names,
                    int nNames, void (*add)(const char *)) {
  int i, found = 0;
  for (i = 0; i < nNames && !found; i++) {
    const char *p = js_array(ini, end_pos, names[i]);
    char raw[64];
    // Present but EMPTY also counts as an answer: js_array returns NULL
    // for `[]`, and without this check the reader would fall to the next name.
    if (!p && js_raw(ini, end_pos, names[i], raw, sizeof raw) && raw[0] == '[')
      return 1;
    if (!p) continue;
    found = 1;
    for (; p; p = js_next(endElement(p))) {
      char key2[CAT_ORDER_DESL];
      const char *f = endElement(p);
      size_t n;
      if (*p != '"') continue;
      n = (size_t)(f - p) - 2;
      if (n + 1 > sizeof key2) continue;
      memcpy(key2, p + 1, n);
      key2[n] = 0;
      add(key2);
    }
  }
  return found;
}

// The settings object inside the response. The RPC returns `[{...}]`, the field
// may be called `settings_json` or `settingsJson`, and — as on the web — the row
// itself serves as the blob when neither of the two exists.
static const char *blobOf(const char *reply, const char **endOut) {
  const char *p = js_root_array(reply);
  const char *obj = p ? p : reply;
  const char *end_pos;
  if (!obj) return NULL;
  while (*obj && (unsigned char)*obj <= ' ') obj++;
  if (*obj != '{') return NULL;
  end_pos = js_end(obj);
  { const char *names[2] = { "\"settings_json\"", "\"settingsJson\"" };
    int i;
    for (i = 0; i < 2; i++) {
      const char *k = strstr(obj, names[i] );
      if (!k || k >= end_pos) continue;
      k = strchr(k, ':');
      if (!k) continue;
      k++;
      while (*k && (unsigned char)*k <= ' ') k++;
      if (*k != '{') continue;   // a serialized string is not applied by halves
      *endOut = js_end(k);
      return k;
    }
  }
  *endOut = end_pos;
  return obj;
}

int cat_order_read(const char *reply) {
  char beforeOrder[CAT_ORDER_MAX][CAT_ORDER_KEY];
  char beforeHidden[CAT_ORDER_MAX][CAT_ORDER_DESL];
  int nBeforeOrder = nOrder, nBeforeHidden = nHidden;
  int hadConfig = hasConfig, changed = 0, i;
  const char *end_pos = NULL, *blob;
  static const char *NAMES_ORDER[4] = {
    "catalog_order_keys", "home_catalog_order", "catalog_order", "order"
  };
  static const char *NAMES_OFF[5] = {
    "disabled_catalog_keys", "hidden_catalog_keys", "catalog_disabled_keys",
    "home_catalog_disabled", "disabled"
  };
  if (!reply || !*reply) { printf("[cat_order] empty reply\n"); return 0; }
  blob = blobOf(reply, &end_pos);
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
    const char *q = reply;
    while (*q && (unsigned char)*q <= ' ') q++;
    if (q[0] == '[' && q[1] == ']')
      printf("[cat_order] the account saved no catalog order in this profile\n");
    else
      printf("[cat_order] no recognizable settings_json in: %.80s\n", reply);
    return 0;
  }

  memcpy(beforeOrder, order, sizeof order);
  memcpy(beforeHidden, hidden, sizeof hidden);
  nOrder = nHidden = 0;

  if (!readItems(blob, end_pos)) {
    int a = readList(blob, end_pos, NAMES_ORDER, 4, addOrder);
    int d = readList(blob, end_pos, NAMES_OFF, 5, addHidden);
    // Neither of the two formats answered: the account has no saved order. It is not an
    // EMPTY order — returning the local list to the start here would wipe the home.
    if (!a && !d) {
      printf("[cat_order] the account saved neither order nor hidden catalogs\n");
      memcpy(order, beforeOrder, sizeof order);
      memcpy(hidden, beforeHidden, sizeof hidden);
      nOrder = nBeforeOrder;
      nHidden = nBeforeHidden;
      return 0;
    }
  }
  hasConfig = 1;

  { char b[16];
    if (js_raw(blob, end_pos, "hide_unreleased_content", b, sizeof b)) {
      hasNLanc = 1; valNLanc = strstr(b, "true") != NULL;
    }
    if (js_raw(blob, end_pos, "hide_catalog_underline", b, sizeof b)) {
      hasUnderline = 1; valUnderline = strstr(b, "true") != NULL;
    } }

  if (nOrder != nBeforeOrder || nHidden != nBeforeHidden ||
      hasConfig != hadConfig) changed = 1;
  for (i = 0; !changed && i < nOrder; i++)
    if (strcmp(order[i], beforeOrder[i])) changed = 1;
  for (i = 0; !changed && i < nHidden; i++)
    if (strcmp(hidden[i], beforeHidden[i])) changed = 1;
  hasOrder = nOrder > 0 || nHidden > 0;
  if (changed) revision++;
  // Prints ALSO when nothing changed, and says which of the two cases it is. An
  // account with no configured order and a read that failed gave the same line
  // (none), and "the home did not obey" could not be answered like that.
  if (changed)
    printf("[cat_order] %d in the account order, %d off\n", nOrder, nHidden);
  else if (!hasOrder)
    printf("[cat_order] the account has no saved catalog order\n");
  return changed;
}

// ---------------------------------------------------------------- consulta

int         cat_order_has_order(void) { return hasOrder; }
int         cat_order_n(void)         { return nOrder; }
const char *cat_order_key(int i)    { return (i >= 0 && i < nOrder) ? order[i] : ""; }
int cat_order_has_config(void) { return hasConfig; }
unsigned cat_order_revision(void) { return revision; }

int cat_order_selected(const char *key2) {
  int i;
  if (!key2 || !key2[0] || cat_order_hidden(key2, key2)) return 0;
  for (i = 0; i < nOrder; i++)
    if (!strcmp(order[i], key2)) return 1;
  return 0;
}

int cat_order_merge(const char *const *local, int nLocal, int *out2, int max) {
  int n = 0, i, j;
  char used[CAT_ORDER_MAX * 8];
  if (!local || !out2 || nLocal < 1) return 0;
  if (nLocal > (int)sizeof used) nLocal = (int)sizeof used;
  memset(used, 0, (size_t)nLocal);
  for (i = 0; i < nOrder; i++)
    for (j = 0; j < nLocal && n < max; j++)
      if (!used[j] && local[j] && !strcmp(local[j], order[i])) {
        out2[n++] = j; used[j] = 1; break;
      }
  // WHAT THE REMOTE DOES NOT KNOW IS NOT LOST: it goes to the end, in the order it
  // already had. Without this loop, every catalog installed after the order had
  // been saved would vanish from the home on every sync.
  for (j = 0; j < nLocal && n < max; j++) if (!used[j]) out2[n++] = j;
  return n;
}

int cat_order_hidden(const char *key2, const char *keyDisable) {
  int i;
  for (i = 0; i < nHidden; i++) {
    if (key2 && key2[0] && !strcmp(hidden[i], key2)) return 1;
    if (keyDisable && keyDisable[0] && !strcmp(hidden[i], keyDisable)) return 1;
  }
  return 0;
}

int cat_order_has_hide_not_released(void) { return hasNLanc; }
int cat_order_hide_not_released(void)     { return valNLanc; }
int cat_order_has_hide_underline(void)   { return hasUnderline; }
int cat_order_hide_underline(void)       { return valUnderline; }

void cat_order_forget(void) {
  nOrder = nHidden = 0;
  hasOrder = 0;
  hasConfig = 0;
  revision++;
  hasNLanc = valNLanc = hasUnderline = valUnderline = 0;
  memset(order, 0, sizeof order);
  memset(hidden, 0, sizeof hidden);
}
