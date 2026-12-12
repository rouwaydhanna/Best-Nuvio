#include "home_state.h"
#include "data.h"
#include "session.h"
#include "profiles.h"
#include "settings.h"
#include "rows.h"
#include "collections.h"
#include "cat_order.h"
#include "addons.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define HOME_STATE_LEGACY "home-estado-v1.txt"
#define HOME_STATE_MAX CAT_ROW_MAX
#define HOME_STATE_BUF (CAT_ROW_MAX * 220 + 640)
#define HOME_STATE_CTX 640

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned gen, ownerHash;
static int valid;
static char context[HOME_STATE_CTX], path_str[64];
// The parts of the current context, so the log says WHAT changed.
static HomeContext partsCurrent;
static char keys[CAT_ROW_MAX][192];
static int nKeys;

static unsigned hashBytes(unsigned h, const void *data, size_t n) {
  const unsigned char *p = (const unsigned char *)data;
  while (n--) h = (h ^ *p++) * 16777619u;
  return h;
}

static unsigned hashText(unsigned h, const char *s) {
  if (s) h = hashBytes(h, s, strlen(s));
  return (h ^ 0xffu) * 16777619u;
}

static unsigned hashOwner(const char *user) {
  unsigned h = 2166136261u;
  return hashText(h, user ? user : "");
}

static void pathIdentity(char *dst, size_t size, unsigned owner, int profile) {
  snprintf(dst, size, "home-estado-%08x-p%d.txt", owner, profile);
}

// THE SIGNATURE IS IN PARTS, and each part answers a different question.
//
// Until 1.4.4 it was a single hash, and any change in it discarded the whole
// in-flight assembly ("montagem descartada: conta/perfil/config mudou no
// meio") and refused the cache at the end. MEASURED in @rawldon's field log
// (Tizen 6, 241 collections): the account's home only appeared at 85 s instead
// of 49 s, and the second pass's cache was also refused — the next startup
// began without a cache. The same line appears 115 times in almost everyone's logs.
//
// The separation that matters for whoever is assembling:
//   IDENTITY (owner, profile, language) and ADDONS (which bases are on)
//     change WHAT was fetched. Data fetched under the old identity cannot go
//     to the new one's screen or disk. It keeps discarding.
//   STRUCTURE (home settings, rows.c, account order, collections) only
//     changes HOW what has already arrived is arranged. What was fetched is
//     still valid: it publishes and reassembles without the network (discovery.c).
static unsigned hashSettings(void) {
  unsigned h = 2166136261u;
  const char *source2;
  h = hashBytes(h, &(int){row_limit()}, sizeof(int));
  h = hashBytes(h, &(int){settings_cw_on()}, sizeof(int));
  h = hashBytes(h, &(int){settings_cw_style()}, sizeof(int));
  h = hashBytes(h, &(int){settings_posters_landscape()}, sizeof(int));
  h = hashBytes(h, &(int){settings_labels_poster()}, sizeof(int));
  h = hashBytes(h, &(int){settings_hero_source()}, sizeof(int));
  source2 = row_hero_source(); h = hashText(h, source2);
  return h;
}

// The chosen list of add-ons is explicit configuration: including it allows
// incorporating catalogs when an add-on is added, without following payload
// changes in the manifest of an already-configured add-on.
//
// `addons_active`, and NOT `addons_has_catalog`, which is what was here. The
// "has a catalog" capability is LEARNED from the manifest, and whoever reads
// the manifest is the assembly itself: the account's list arrives with
// catalogo=1 (optimistic assumption, addons.c) and the stream-only addon
// becomes 0 midway through the pass. The signature changed because of the
// reading the assembly had just done, and it discarded itself on the startup
// of any account with a stream-only or subtitle-only addon (from reading the
// code; the field log doesn't separate this cause from the collections).
// On/off is the person's choice; capability is not.
static unsigned hashAddons(void) {
  unsigned h = 2166136261u;
  int i;
  h = hashBytes(h, &(int){addons_n()}, sizeof(int));
  for (i = 0; i < addons_n(); i++) {
    h = hashText(h, addons_base(i));
    h = hashBytes(h, &(int){addons_active(i)}, sizeof(int));
  }
  return h;
}

// rows.c is TWO things in the same table: the person's choice (hidden,
// shape, size, local order) and the REGISTRY of every key ever seen, which
// discovery (row_register of all candidates) and the home (collection rows,
// row_mirror_order) rewrite on their own on every assembly. Hashing the raw
// table made the registry count as "config changed". In the same log the cache
// of the second assembly was refused 0.9 s after "[home] 24 fileiras na tela"
// — which is when the home registers the collection rows. The link is from
// reading the code; it wasn't measured on the device.
//
// Without a local order, position in the table is only a mirror of the home,
// so only the lines with a choice enter, and without order (a sum, which
// doesn't depend on position). With a local order the position IS a choice,
// and the whole table enters in sequence.
static unsigned hashRows(void) {
  unsigned h = 2166136261u, sum = 0;
  int i, n = row_n(), order = row_has_order();
  h = hashBytes(h, &order, sizeof order);
  for (i = 0; i < n; i++) {
    const char *c = row_key(i);
    int hidden = row_line_hidden(i), kind = row_line_kind(i);
    int size = row_line_size(i), accountHidden = cat_order_hidden(c, "");
    unsigned l;
    if (!order && !hidden && kind == ROW_KIND_AUTO && size == ROW_SIZE_DEFAULT &&
        !accountHidden)
      continue;
    l = hashText(2166136261u, c);
    l = hashBytes(l, &hidden, sizeof hidden);
    l = hashBytes(l, &kind, sizeof kind);
    l = hashBytes(l, &size, sizeof size);
    l = hashBytes(l, &accountHidden, sizeof accountHidden);
    if (order) h = hashBytes(h, &l, sizeof l);
    else sum += l;
  }
  return hashBytes(h, &sum, sizeof sum);
}

static unsigned hashOrderAccount(void) {
  unsigned h = 2166136261u;
  int i;
  h = hashBytes(h, &(int){cat_order_has_order()}, sizeof(int));
  h = hashBytes(h, &(int){cat_order_n()}, sizeof(int));
  for (i = 0; i < cat_order_n(); i++) h = hashText(h, cat_order_key(i));
  h = hashBytes(h, &(int){cat_order_has_hide_not_released()}, sizeof(int));
  h = hashBytes(h, &(int){cat_order_hide_not_released()}, sizeof(int));
  h = hashBytes(h, &(int){cat_order_has_hide_underline()}, sizeof(int));
  h = hashBytes(h, &(int){cat_order_hide_underline()}, sizeof(int));
  return h;
}

// Collections define structural rows. Names and ids are part of the
// configuration; art URLs may update without creating another row.
static unsigned hashCollections(void) {
  unsigned h = 2166136261u;
  int i;
  h = hashBytes(h, &(int){col_n()}, sizeof(int));
  for (i = 0; i < col_n(); i++) {
    const ColFolder *f = col_folder(i);
    int s;
    if (!f) continue;
    h = hashText(h, f->group);
    h = hashText(h, f->id);
    h = hashBytes(h, &f->nSources, sizeof f->nSources);
    for (s = 0; s < f->nSources; s++) {
      const ColSource *src = &f->sources[s];
      h = hashText(h, src->prov); h = hashText(h, src->addonId);
      h = hashText(h, src->base); h = hashText(h, src->type);
      h = hashText(h, src->catId); h = hashText(h, src->tmdbKind);
      h = hashBytes(h, &src->tmdbId, sizeof src->tmdbId);
      h = hashText(h, src->media); h = hashText(h, src->sort);
      h = hashText(h, src->order); h = hashBytes(h, &src->traktList, sizeof src->traktList);
    }
  }
  return h;
}

void home_state_context(HomeContext *c) {
  const char *u = session_user();
  if (!c) return;
  // The hash only chooses the file name; the full identity in the content
  // prevents accepting another account's snapshot even in case of a hash collision.
  snprintf(c->identity, sizeof c->identity, "owner=%zu:%s|p=%d|l=%d",
           u ? strlen(u) : 0, u ? u : "", c->profile = profiles_active(),
           settings_lang_english());
  c->addons = hashAddons();
  c->settings = hashSettings();
  c->rows = hashRows();
  c->orderAccount = hashOrderAccount();
  c->collections = hashCollections();
}

int home_state_changes(const HomeContext *a, const HomeContext *b) {
  int m = 0;
  if (!a || !b) return HOME_STATE_CHANGED_IDENTITY;
  if (strcmp(a->identity, b->identity)) m |= HOME_STATE_CHANGED_IDENTITY;
  if (a->addons != b->addons) m |= HOME_STATE_CHANGED_ADDONS;
  if (a->settings != b->settings) m |= HOME_STATE_CHANGED_SETTINGS;
  if (a->rows != b->rows) m |= HOME_STATE_CHANGED_ROWS;
  if (a->orderAccount != b->orderAccount) m |= HOME_STATE_CHANGED_ORDER_ACCOUNT;
  if (a->collections != b->collections) m |= HOME_STATE_CHANGED_COLLECTIONS;
  return m;
}

const char *home_state_changes_text(int m, char *buf, unsigned size) {
  static const struct { int bit; const char *name_str; } parts[] = {
    { HOME_STATE_CHANGED_IDENTITY,   "identidade" },
    { HOME_STATE_CHANGED_ADDONS,       "addons" },
    { HOME_STATE_CHANGED_SETTINGS,      "ajustes" },
    { HOME_STATE_CHANGED_ROWS,     "fileiras" },
    { HOME_STATE_CHANGED_ORDER_ACCOUNT,  "ordem-da-conta" },
    { HOME_STATE_CHANGED_COLLECTIONS,     "colecoes" },
  };
  size_t k, used = 0;
  if (!buf || !size) return "";
  buf[0] = 0;
  for (k = 0; k < sizeof parts / sizeof parts[0]; k++) {
    int e;
    if (!(m & parts[k].bit)) continue;
    e = snprintf(buf + used, size - used, "%s%s", used ? "+" : "", parts[k].name_str);
    if (e < 0 || (size_t)e >= size - used) break;
    used += (size_t)e;
  }
  if (!buf[0]) snprintf(buf, size, "nada");
  return buf;
}

static void contextText(const HomeContext *c, char *out, size_t size) {
  snprintf(out, size, "%s|ad=%08x|cfg=%08x.%08x.%08x.%08x", c->identity,
           c->addons, c->settings, c->rows, c->orderAccount, c->collections);
}

static void contextCurrent(char *out, size_t size, unsigned *owner, int *profile,
                          HomeContext *parts) {
  HomeContext c;
  home_state_context(&c);
  contextText(&c, out, size);
  if (owner) *owner = hashOwner(session_user());
  if (profile) *profile = c.profile;
  if (parts) *parts = c;
}

static void loadSnapshot(const char *current, const char *file) {
  char *blob = data_read(file), *line, *next;
  valid = 0;
  nKeys = 0;
  if (!blob) return;
  line = blob;
  next = strchr(line, '\n');
  if (next) *next++ = 0;
  if (!strncmp(line, "ctx\t", 4) && !strcmp(line + 4, current)) {
    valid = 1;
    while (next && *next && nKeys < HOME_STATE_MAX) {
      char *end_pos = strchr(next, '\n');
      char key2[192];
      int n;
      if (end_pos) *end_pos = 0;
      if (!strncmp(next, "row\t", 4)) {
        n = (int)strcspn(next + 4, "\t\r\n");
        if (n > 0 && n < (int)sizeof key2) {
          memcpy(key2, next + 4, (size_t)n); key2[n] = 0;
          snprintf(keys[nKeys++], sizeof keys[0], "%s", key2);
        }
      }
      if (!end_pos) break;
      next = end_pos + 1;
    }
  }
  free(blob);
}

void home_state_start(void) {
  char current[HOME_STATE_CTX], file[64];
  unsigned owner;
  int profile;
  HomeContext parts;
  contextCurrent(current, sizeof current, &owner, &profile, &parts);
  pathIdentity(file, sizeof file, owner, profile);
  pthread_mutex_lock(&lock);
  partsCurrent = parts;
  snprintf(context, sizeof context, "%s", current);
  snprintf(path_str, sizeof path_str, "%s", file);
  ownerHash = owner;
  loadSnapshot(current, file);
  gen++;
  pthread_mutex_unlock(&lock);
}

unsigned home_state_gen(void) {
  char current[HOME_STATE_CTX], file[64];
  unsigned owner;
  int profile, swapped, changed = 0;
  unsigned g;
  HomeContext parts;
  contextCurrent(current, sizeof current, &owner, &profile, &parts);
  pathIdentity(file, sizeof file, owner, profile);
  pthread_mutex_lock(&lock);
  swapped = strcmp(current, context) != 0;
  if (swapped) {
    changed = home_state_changes(&partsCurrent, &parts);
    partsCurrent = parts;
    snprintf(context, sizeof context, "%s", current);
    snprintf(path_str, sizeof path_str, "%s", file);
    ownerHash = owner;
    // This process may still hold CatItems from the previous owner/profile.
    // A persisted snapshot for the destination is useful after a fresh app
    // start (home_state_start), but cannot attest that the live catalogue
    // has already switched to that identity. Keep runtime state invalid until
    // the new generation publishes and saves its own rows.
    valid = 0; nKeys = 0;
    gen++;
  }
  g = gen;
  pthread_mutex_unlock(&lock);
  // WHAT CHANGED, by name. Without this the field log only had the effect
  // ("montagem descartada") and never the cause — and it took reading code to
  // guess that it was the collections arriving and the row registry.
  if (swapped) {
    char txt[96];
    printf("[home_state] context changed (%s): generation %u\n",
           home_state_changes_text(changed, txt, sizeof txt), g);
    fflush(stdout);
  }
  return g;
}

int home_state_context_valid(void) {
  int r;
  pthread_mutex_lock(&lock); r = valid; pthread_mutex_unlock(&lock);
  return r;
}

int home_state_has_row(const char *key2) {
  int i, r = 0;
  if (!key2 || !key2[0]) return 0;
  pthread_mutex_lock(&lock);
  if (valid)
    for (i = 0; i < nKeys; i++) if (!strcmp(keys[i], key2)) { r = 1; break; }
  pthread_mutex_unlock(&lock);
  return r;
}

int home_state_order_row(const char *key2) {
  int i, r = -1;
  if (!key2 || !key2[0]) return -1;
  pthread_mutex_lock(&lock);
  if (valid)
    for (i = 0; i < nKeys; i++) if (!strcmp(keys[i], key2)) { r = i; break; }
  pthread_mutex_unlock(&lock);
  return r;
}

int home_state_amount_rows(void) {
  int n;
  pthread_mutex_lock(&lock); n = valid ? nKeys : 0; pthread_mutex_unlock(&lock);
  return n;
}

int home_state_save_if_gen(const CatRow *rows_, int n, unsigned expected) {
  char current[HOME_STATE_CTX], file[64], buf[HOME_STATE_BUF];
  char fresh_ones[HOME_STATE_MAX][192];
  unsigned owner;
  int profile, i, j, newN = 0;
  size_t used = 0;
  contextCurrent(current, sizeof current, &owner, &profile, NULL);
  pathIdentity(file, sizeof file, owner, profile);
  if (!rows_ || n < 0 || n > HOME_STATE_MAX) return 0;
  // Reconcile account/profile/config first. A publisher started under an old
  // context must not make that context current again while saving its snapshot.
  (void)home_state_gen();
  pthread_mutex_lock(&lock);
  if (gen != expected || strcmp(current, context) || strcmp(file, path_str)) {
    pthread_mutex_unlock(&lock); return 0;
  }
  for (i = 0; i < n; i++) {
    if (!rows_[i].key2[0]) continue;
    for (j = 0; j < newN; j++) if (!strcmp(fresh_ones[j], rows_[i].key2)) break;
    if (j == newN) snprintf(fresh_ones[newN++], sizeof fresh_ones[0], "%s", rows_[i].key2);
  }
  used = (size_t)snprintf(buf, sizeof buf, "ctx\t%s\n", current);
  for (i = 0; i < newN && used < sizeof buf; i++) {
    int written = snprintf(buf + used, sizeof buf - used, "row\t%s\n", fresh_ones[i]);
    if (written < 0 || (size_t)written >= sizeof buf - used) break;
    used += (size_t)written;
  }
  // The structure accepted in memory/disk only advances when the whole snapshot
  // was written. A storage failure keeps the last good configuration.
  if (used < sizeof buf && data_write(file, buf)) {
    nKeys = newN;
    memcpy(keys, fresh_ones, sizeof fresh_ones);
    valid = 1;
    pthread_mutex_unlock(&lock);
    return 1;
  }
  pthread_mutex_unlock(&lock);
  return 0;
}

void home_state_save(const CatRow *rows_, int n) {
  (void)home_state_save_if_gen(rows_, n, home_state_gen());
}

int home_state_identity_gen(unsigned expected, char *owner, unsigned sizeOwner,
                                  int *profile) {
  char current[HOME_STATE_CTX], file[64]; unsigned hash; int p, ok;
  contextCurrent(current, sizeof current, &hash, &p, NULL);
  pathIdentity(file, sizeof file, hash, p);
  (void)home_state_gen();
  pthread_mutex_lock(&lock);
  ok = gen == expected && !strcmp(current, context) && !strcmp(file, path_str);
  if (ok && owner && sizeOwner) snprintf(owner, sizeOwner, "%s", session_user() ? session_user() : "");
  if (ok && profile) *profile = p;
  pthread_mutex_unlock(&lock);
  return ok;
}

void home_state_forget(void) {
  unsigned owner;
  int p;
  pthread_mutex_lock(&lock);
  owner = ownerHash;
  for (p = 1; p <= ACCOUNT_PROFILE_MAX; p++) {
    char file[64];
    pathIdentity(file, sizeof file, owner, p);
    data_erase(file);
  }
  data_erase(HOME_STATE_LEGACY);
  valid = 0; nKeys = 0; gen++;
  pthread_mutex_unlock(&lock);
}
