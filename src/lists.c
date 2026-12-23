// See lists.h for what each source really delivers. Here lives the HOW.
#include "lists.h"
#include "trakt.h"
#include "simkl_auth.h"
#include "cloud.h"
#include "discovery.h"
#include "collections.h"
#include "rows.h"
#include "data.h"
#include "profiles.h"
#include "net.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>

// THE TABLE IS SHARED WITH A NETWORK THREAD, so everything the screen reads goes through
// this lock. It is the same discipline as vtLock in discovery.c: the thread
// writes the whole batch at once and the screen never sees half a list.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static LstList  table[LST_MAX];
static int       nTable;
static char      notice[160];
static int       threadLive;
static unsigned  gen;          // invalidates the result of a replaced request

// WHAT THIS THREAD WENT TO REQUEST. Copied under the lock before leaving, so the thread never
// reads a request the person already replaced.
enum { PED_NOTHING = 0, PED_TRAKT_MY, PED_TRAKT_SEARCH, PED_SIMKL_ITEMS };
static int  request;
static char termSearch[96];

// --------------------------------------------------------------- fixadas

typedef struct {
  int  source2;
  char id[96];       // traktId as text, colId, or the Simkl state
  char media[8];
  int  inHome;
  char title_text[128];
  char author[64];
} LstPinned;
static LstPinned pinned[LST_FIX_MAX];
static int     nPinned;
static int     pinnedRead;
static int     profileRead = -1;

const char *lst_file(void) {
  static char name_str[64];
  int p = profiles_active();
  if (p <= 0) { snprintf(name_str, sizeof name_str, "listas.txt"); return name_str; }
  snprintf(name_str, sizeof name_str, "listas-p%d.txt", p);
  return name_str;
}

// TSV field: tab and line break become a space. A list title with a
// tab inside splits the line in two and the next read gets garbage — the
// same guard schedule.c already has.
static void clean(char *dst, size_t size, const char *s) {
  size_t i = 0;
  if (!size) return;
  if (!s) { dst[0] = 0; return; }
  for (; s[i] && i + 1 < size; i++)
    dst[i] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
  dst[i] = 0;
}

// The KEY of a list, which is what survives in the file. The Trakt id is
// numeric, the collection's is text and the Simkl's is the state name: a single field
// covers the three because they never mix (the source goes on the same line).
static void keyOf(const LstList *l, char *dst, size_t n) {
  if (!l) { if (n) dst[0] = 0; return; }
  if (l->source2 == LST_TRAKT)      snprintf(dst, n, "%ld", l->traktId);
  else if (l->source2 == LST_NUVIO) snprintf(dst, n, "%s", l->colId);
  else                            snprintf(dst, n, "%s", l->state);
}

static const char *nameSource(int f) {
  return f == LST_TRAKT ? "trakt" : f == LST_SIMKL ? "simkl" : "nuvio";
}
static int sourceOfName(const char *s) {
  if (!strcmp(s, "trakt")) return LST_TRAKT;
  if (!strcmp(s, "simkl")) return LST_SIMKL;
  return LST_NUVIO;
}

static void applyHome(void);

static void writePinned(void) {
  char txt[LST_FIX_MAX * 320 + 256];
  size_t k = 0;
  int i;
  // The comment goes IN THE FILE, for the same reason as in rows.c: whoever
  // finds it first will be someone debugging another person's TV.
  k += (size_t)snprintf(txt + k, sizeof txt - k,
      "# Listas fixadas na Biblioteca deste perfil.\n"
      "# fonte\\tid\\tmidia\\tnaHome\\ttitulo\\tautor\n");
  for (i = 0; i < nPinned && k + 320 < sizeof txt; i++)
    k += (size_t)snprintf(txt + k, sizeof txt - k, "%s\t%s\t%s\t%d\t%s\t%s\n",
                          nameSource(pinned[i].source2), pinned[i].id,
                          pinned[i].media[0] ? pinned[i].media : "-",
                          pinned[i].inHome, pinned[i].title_text, pinned[i].author);
  data_write(lst_file(), txt);
}

static void readPinned(void) {
  char *b, *line, *end_pos;
  int p = profiles_active();
  if (pinnedRead && p == profileRead) return;
  nPinned = 0; pinnedRead = 1; profileRead = p;
  b = data_read(lst_file());
  if (!b) { applyHome(); return; }
  for (line = b; *line; line = end_pos) {
    char *field[6]; int c = 0; char *s;
    end_pos = strchr(line, '\n');
    if (end_pos) *end_pos++ = 0; else end_pos = line + strlen(line);
    if (line[0] == '#' || !line[0]) continue;
    field[c++] = line;
    for (s = line; *s && c < 6; s++) if (*s == '\t') { *s = 0; field[c++] = s + 1; }
    if (c < 5 || nPinned >= LST_FIX_MAX) continue;
    { LstPinned *f = &pinned[nPinned];
      memset(f, 0, sizeof *f);
      f->source2 = sourceOfName(field[0]);
      snprintf(f->id, sizeof f->id, "%s", field[1]);
      if (strcmp(field[2], "-")) snprintf(f->media, sizeof f->media, "%s", field[2]);
      // Lines from before "ALL" say MOVIE because that was the only default,
      // never because someone chose it: they open with everything too.
      if (f->source2 == LST_TRAKT && !strcmp(f->media, "MOVIE"))
        snprintf(f->media, sizeof f->media, "ALL");
      f->inHome = atoi(field[3]) ? 1 : 0;
      snprintf(f->title_text, sizeof f->title_text, "%s", field[4]);
      if (c > 5) snprintf(f->author, sizeof f->author, "%s", field[5]);
      if (f->id[0] && f->title_text[0]) nPinned++; }
  }
  free(b);
  // PROFILE SWITCH: the folders the Home receives are the ACTIVE profile's. Without
  // reapplying here, whoever switched profile would keep the previous profile's rows
  // until reopening the Library.
  applyHome();
}

static int findPinned(const LstList *l) {
  char ch[96];
  int i;
  if (!l) return -1;
  keyOf(l, ch, sizeof ch);
  for (i = 0; i < nPinned; i++)
    if (pinned[i].source2 == l->source2 && !strcmp(pinned[i].id, ch)) return i;
  return -1;
}

int lst_pinned(const LstList *l) { readPinned(); return findPinned(l) >= 0; }
int lst_in_home(const LstList *l) {
  int i;
  readPinned();
  i = findPinned(l);
  return i >= 0 && pinned[i].inHome;
}

int lst_toggle_pinned(const LstList *l) {
  int i;
  readPinned();
  i = findPinned(l);
  if (i >= 0) {
    // Unpinning also removes it from the Home: the row existed because the list was
    // pinned here. Leaving the row orphaned would give a line on the home that no
    // screen knows how to turn off anymore.
    memmove(&pinned[i], &pinned[i + 1], sizeof pinned[0] * (size_t)(nPinned - i - 1));
    nPinned--;
    writePinned();
    applyHome();
    return 0;
  }
  if (nPinned >= LST_FIX_MAX) return 0;
  { LstPinned *f = &pinned[nPinned];
    memset(f, 0, sizeof *f);
    f->source2 = l->source2;
    keyOf(l, f->id, sizeof f->id);
    snprintf(f->media, sizeof f->media, "%s", l->media);
    clean(f->title_text, sizeof f->title_text, l->title_text);
    clean(f->author, sizeof f->author, l->author);
    nPinned++; }
  writePinned();
  return 1;
}

int lst_accepts_home(const LstList *l, const char **because) {
  if (because) *because = "";
  if (!l) return 0;
  if (l->source2 == LST_SIMKL) {
    // See lists.h: the collection row knows how to request addon catalog, TMDB and
    // Trakt. There is no Simkl provider in discovery.c, and inventing one here would be
    // a second row mechanism to maintain.
    if (because) *because = "The Home cannot fetch Simkl lists yet";
    return 0;
  }
  if (l->source2 == LST_TRAKT && l->traktId <= 0) {
    if (because) *because = "This list has no Trakt id";
    return 0;
  }
  if (l->source2 == LST_TRAKT && !cloud_trakt_client()[0]) {
    if (because) *because = "This build has no Trakt key";
    return 0;
  }
  return 1;
}

// THE LIST BECOMES A COLLECTION FOLDER. There is no new format: it is the same ColSource that
// collections.c builds when the site's editor saves provider "trakt", and that is why
// desc_see_all_source fetches the items without a new line of code.
#define LST_GROUP_HOME "My lists"

static void applyHome(void) {
  // ColFolder includes 32 sources; 24 folders exceed the SDLThread's stack on
  // Android TV even before entering the loop. col_extra_set copies the batch,
  // so the temporary area can be freed right after the call.
  ColFolder *folders = calloc(LST_FIX_MAX, sizeof *folders);
  int n = 0, i;
  if (!folders) { col_extra_set(NULL, 0); return; }
  for (i = 0; i < nPinned && n < LST_FIX_MAX; i++) {
    ColFolder *v;
    if (!pinned[i].inHome || pinned[i].source2 != LST_TRAKT) continue;
    v = &folders[n];
    memset(v, 0, sizeof *v);
    snprintf(v->group, sizeof v->group, "%s", LST_GROUP_HOME);
    snprintf(v->groupId, sizeof v->groupId, "%s", "listas_fixadas");
    snprintf(v->id, sizeof v->id, "lista_trakt_%s", pinned[i].id);
    snprintf(v->title, sizeof v->title, "%s", pinned[i].title_text);
    { ColSource *s = &v->sources[0];
      snprintf(s->prov, sizeof s->prov, "trakt");
      s->traktList = atol(pinned[i].id);
      snprintf(s->title, sizeof s->title, "%s", pinned[i].title_text);
      snprintf(s->media, sizeof s->media, "%s",
               pinned[i].media[0] ? pinned[i].media : "ALL");
      snprintf(s->sort, sizeof s->sort, "rank");
      snprintf(s->order, sizeof s->order, "asc");
      v->nSources = 1; }
    n++;
  }
  col_extra_set(folders, n);
  free(folders);
}

int lst_toggle_home(const LstList *l) {
  int i;
  const char *because;
  if (!lst_accepts_home(l, &because)) return 0;
  readPinned();
  // Taking it to the Home IMPLIES pinning: the folder the Home draws is built
  // from the file's line, and without the line there is nothing to build.
  i = findPinned(l);
  if (i < 0) { if (!lst_toggle_pinned(l)) return 0; i = findPinned(l); }
  if (i < 0) return 0;
  pinned[i].inHome = !pinned[i].inHome;
  writePinned();
  if (l->source2 == LST_NUVIO) {
    // The Nuvio folder is ALREADY a collection and already has its own row on the Home — its
    // GROUP's. What changes is the on/off of that row in rows.c, which
    // is where that choice lives for all the other home rows. Creating a
    // second row for the same folder would show it twice.
    char key2[192] = "";
    int j, k;
    for (j = 0; j < col_n(); j++) {
      const ColFolder *f = col_folder(j);
      if (f && !strcmp(f->id, l->colId)) {
        col_key_group(f->group, key2, sizeof key2); break; }
    }
    for (k = 0; key2[0] && k < row_n(); k++) {
      if (strcmp(row_key(k), key2)) continue;
      if (pinned[i].inHome) { int e = 0; row_add(k, &e); }
      else                   row_remove(k);
      break;
    }
  } else applyHome();
  return pinned[i].inHome;
}

void lst_start(void) {
  pinnedRead = 0;
  readPinned();
  applyHome();
}

void lst_forget(void) {
  pthread_mutex_lock(&lock);
  nTable = 0; notice[0] = 0; gen++;
  pthread_mutex_unlock(&lock);
  nPinned = 0; pinnedRead = 0; profileRead = -1;
  col_extra_set(NULL, 0);
}

void lst_forget_account(void) {
  // Delete BEFORE freeing the memory: lst_file() depends on profiles_active(),
  // which is still valid here, and not on what was left in `profileRead`.
  data_erase(lst_file());
  lst_forget();
}

// ------------------------------------------------------------ leitura JSON

// RAW VALUE OF A DEPTH-1 KEY, and not js_raw.
//
// js_raw matches the FIRST occurrence of the name in the text, which is right in the
// shallow documents it was born for and wrong here: Trakt's list object
// has "ids" at the root and ANOTHER "ids" inside "user", and the order of fields
// in the response is no API contract. With the order swapped, the list's id
// would become the owner's slug — silently, because the symptom would be a list
// that opens empty. It is the same reason js_text_root_em exists.
//
// Requires ':' after the name: without that `{"type":"list","list":{...}}` would match
// the VALUE "list" before reaching the key.
static int rawRoot(const char *ini, const char *end_pos, const char *key2,
                     char *dst, size_t size) {
  const char *p;
  size_t nKey;
  int prof = 0;
  if (!ini || !key2 || !dst || !size) return 0;
  dst[0] = 0;
  nKey = strlen(key2);
  p = strchr(ini, '{');
  if (!p || (end_pos && p >= end_pos)) return 0;
  for (; *p && (!end_pos || p < end_pos); p++) {
    if (*p == '"') {
      const char *i2 = p + 1, *q = i2, *v, *f;
      size_t n;
      while (*q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (!*q) return 0;   // a reply cut in the middle of a text
      if (prof != 1 || (size_t)(q - i2) != nKey || strncmp(i2, key2, nKey)) {
        p = *q ? q : q - 1;
        continue;
      }
      v = q + 1;
      while (*v == ' ' || *v == '\n' || *v == '\t' || *v == '\r') v++;
      if (*v != ':') { p = *q ? q : q - 1; continue; }
      for (v++; *v == ' ' || *v == '\n' || *v == '\t' || *v == '\r'; v++) ;
      if (*v == '{' || *v == '[') f = js_end(v);
      else if (*v == '"') {
        const char *r = v + 1;
        while (*r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
        f = *r ? r + 1 : r;
      } else { const char *r = v;
        while (*r && *r != ',' && *r != '}' && *r != ']') r++; f = r; }
      n = (size_t)(f - v);
      if (n + 1 > size) return 0;
      memcpy(dst, v, n);
      dst[n] = 0;
      return 1;
    }
    if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') { if (--prof <= 0) break; }
  }
  return 0;
}

// A TRAKT LIST OBJECT -> LstList. It serves the three formats because the
// three carry the SAME object; what changes is the envelope around it.
static int readListTrakt(const char *p, const char *f, LstList *d) {
  memset(d, 0, sizeof *d);
  d->source2 = LST_TRAKT;
  d->likes = -1;
  d->items = -1;
  js_text_root_em(p, f, "name", d->title_text, sizeof d->title_text);
  if (!d->title_text[0]) return 0;
  js_text_root_em(p, f, "description", d->description, sizeof d->description);
  // `ids` AND `user` are sibling objects and both have "slug". The numeric id lives
  // in ids.trakt; the owner's nickname lives in user.username. Reading with raw js_num/
  // js_text would match whichever appeared first in the text, so each one is
  // read INSIDE its own object.
  { char ids[256] = "";
    if (rawRoot(p, f, "ids", ids, sizeof ids))
      d->traktId = (long)js_num(ids, ids + strlen(ids), "trakt", 0.0); }
  { char usr[400] = "";
    if (rawRoot(p, f, "user", usr, sizeof usr)) {
      const char *uf = usr + strlen(usr);
      if (!js_text_root_em(usr, uf, "username", d->author, sizeof d->author))
        js_text(usr, uf, "slug", d->author, sizeof d->author); } }
  d->items    = (int)js_num(p, f, "item_count", -1.0);
  d->likes = (int)js_num(p, f, "likes", -1.0);
  if (d->likes < 0) d->likes = (int)js_num(p, f, "like_count", -1.0);
  // MEDIA TYPE: a Trakt list mixes movies and series, so it opens with both.
  // The default used to be movies, and a list of shows opened empty.
  snprintf(d->media, sizeof d->media, "ALL");
  return 1;
}

int lst_read_trakt(const char *json, int envelope) {
  const char *p;
  int n = 0;
  if (!json) return 0;
  p = *json == '[' ? js_root_array(json) : NULL;
  for (; p && *p == '{' && n < LST_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    if (envelope) {
      char inside[1600];
      if (!rawRoot(p, f, "list", inside, sizeof inside)) continue;
      if (readListTrakt(inside, inside + strlen(inside), &table[n])) n++;
    } else if (readListTrakt(p, f, &table[n])) n++;
  }
  nTable = n;
  return n;
}

// SIMKL ITEMS. The envelope is {"movies":[{"movie":{...}}]} or
// {"shows":[{"show":{...}}]}; what matters from the item is the title, the year and the
// ids.imdb — with the imdb, trakt_decorate_batch resolves art and synopsis through
// Cinemeta with no credential at all, which is the same path as the "Continuar
// assistindo" row.
int lst_read_simkl_items(const char *json, int series2, CatItem *dst, int max) {
  const char *vec = series2 ? "shows" : "movies";
  const char *inner = series2 ? "show" : "movie";
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_array(json, NULL, vec); p && *p == '{' && n < max;
       p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char obj[900] = "";
    const char *oi = p, *of = f;
    CatItem *d = &dst[n];
    char imdb[32] = "";
    if (rawRoot(p, f, inner, obj, sizeof obj)) { oi = obj; of = obj + strlen(obj); }
    memset(d, 0, sizeof *d);
    js_text_root_em(oi, of, "title", d->title_text, sizeof d->title_text);
    { char ids[300] = "";
      if (rawRoot(oi, of, "ids", ids, sizeof ids))
        js_text(ids, ids + strlen(ids), "imdb", imdb, sizeof imdb); }
    if (!d->title_text[0] || !imdb[0]) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->kind, sizeof d->kind, "%s", series2 ? "series" : "movie");
    { int year = (int)js_num(oi, of, "year", 0.0);
      if (year > 1800) snprintf(d->meta, sizeof d->meta, "%d", year); }
    n++;
  }
  return n;
}

// ------------------------------------------------------------ fontes locais

// NUVIO: the account's collection folders. Zero requests — they are already in memory
// (sync_pull_collections -> col_set_json). One folder per list, with the GROUP
// as author: it is how the person recognizes where it came from in the account.
static int buildNuvio(void) {
  int i, n = 0;
  for (i = 0; i < col_n() && n < LST_MAX; i++) {
    const ColFolder *f = col_folder(i);
    LstList *d;
    if (!f || !f->title[0] || !f->nSources) continue;
    // The folder that THIS SCREEN created for the Home does not come back as a "Nuvio list":
    // it is a Trakt list pinned here, and it would show up twice.
    if (!strcmp(f->group, LST_GROUP_HOME)) continue;
    d = &table[n];
    memset(d, 0, sizeof *d);
    d->source2 = LST_NUVIO;
    d->items = -1;
    d->likes = -1;
    snprintf(d->title_text, sizeof d->title_text, "%s", f->title);
    snprintf(d->author, sizeof d->author, "%s", f->group);
    snprintf(d->colId, sizeof d->colId, "%s", f->id);
    n++;
  }
  nTable = n;
  if (!n) snprintf(notice, sizeof notice,
                   "No collection in your Nuvio account yet");
  return n;
}

// SIMKL: the five tracking states. There is no request to LIST — the
// states are fixed in the API; only what the person opens is downloaded.
static const struct { const char *state; const char *label2; } SMK[] = {
  { "watching",    "Watching" },
  { "plantowatch", "Plan to watch" },
  { "completed",   "Completed" },
  { "hold",        "On hold" },
  { "dropped",     "Dropped" },
};
static int buildSimkl(void) {
  int i, n = 0;
  if (!simkl_auth_token()[0]) {
    nTable = 0;
    snprintf(notice, sizeof notice,
             "Connect your Simkl account in Settings to see these lists");
    return 0;
  }
  for (i = 0; i < (int)(sizeof SMK / sizeof SMK[0]); i++) {
    LstList *d = &table[n++];
    memset(d, 0, sizeof *d);
    d->source2 = LST_SIMKL;
    d->items = -1;
    d->likes = -1;
    snprintf(d->title_text, sizeof d->title_text, "%s", SMK[i].label2);
    snprintf(d->state, sizeof d->state, "%s", SMK[i].state);
    snprintf(d->media, sizeof d->media, "MOVIE");
  }
  nTable = n;
  return n;
}

static int buildPinned(void) {
  int i, n = 0;
  readPinned();
  for (i = 0; i < nPinned && n < LST_MAX; i++) {
    LstList *d = &table[n++];
    memset(d, 0, sizeof *d);
    d->source2 = pinned[i].source2;
    d->items = -1;
    d->likes = -1;
    snprintf(d->title_text, sizeof d->title_text, "%s", pinned[i].title_text);
    snprintf(d->author, sizeof d->author, "%s", pinned[i].author);
    snprintf(d->media, sizeof d->media, "%s", pinned[i].media);
    if (pinned[i].source2 == LST_TRAKT)      d->traktId = atol(pinned[i].id);
    else if (pinned[i].source2 == LST_NUVIO) snprintf(d->colId, sizeof d->colId, "%s", pinned[i].id);
    else                                  snprintf(d->state, sizeof d->state, "%s", pinned[i].id);
  }
  nTable = n;
  if (!n) snprintf(notice, sizeof notice,
                   "Nothing pinned yet. Open a list and choose Pin to Library.");
  return n;
}

// ------------------------------------------------------------ fio de rede

static void escape(const char *s, char *dst, size_t n) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') dst[k++] = (char)c;
    else { snprintf(dst + k, n - k, "%%%02X", c); k += 3; }
  }
  dst[k] = 0;
}

static void *threadLists(void *u) {
  char url[300], term[300], *body_text = NULL;
  int which;
  unsigned my2;
  (void)u;
  pthread_mutex_lock(&lock);
  which = request; my2 = gen;
  escape(termSearch, term, sizeof term);
  pthread_mutex_unlock(&lock);

  if (which == PED_TRAKT_MY) {
    const char *cab[4];
    char aut[200], key2[160];
    if (trakt_headers(cab, aut, sizeof aut, key2, sizeof key2))
      body_text = net_download_with("https://api.trakt.tv/users/me/lists", 15, cab);
  } else {
    // PUBLIC: only the APP's client id, no token — the same header
    // that discovery.c uses in /lists/<id>/items and that the web uses in
    // buildTraktHeaders. Someone with no Trakt account can still search.
    const char *cli = cloud_trakt_client();
    if (cli[0]) {
      char key2[200];
      const char *cab[] = { "trakt-api-version: 2", NULL, NULL };
      snprintf(key2, sizeof key2, "trakt-api-key: %s", cli);
      cab[1] = key2;
      if (term[0])
        snprintf(url, sizeof url,
                 "https://api.trakt.tv/search/list?query=%s&limit=%d", term, LST_MAX);
      else
        snprintf(url, sizeof url,
                 "https://api.trakt.tv/lists/trending?limit=%d", LST_MAX);
      body_text = net_download_with(url, 15, cab);
    }
  }

  pthread_mutex_lock(&lock);
  if (my2 != gen) { pthread_mutex_unlock(&lock); free(body_text); return NULL; }
  nTable = 0;
  if (body_text) lst_read_trakt(body_text, which != PED_TRAKT_MY);
  if (!nTable) {
    if (which == PED_TRAKT_MY)
      snprintf(notice, sizeof notice, trakt_active()
               ? "You have not created any lists on Trakt yet"
               : "Connect your Trakt account in Settings to see your lists");
    else if (!cloud_trakt_client()[0])
      snprintf(notice, sizeof notice, "This build has no Trakt key");
    else
      snprintf(notice, sizeof notice, "No public list for this term");
  }
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  free(body_text);
  printf("[lists] %s: %d\n",
         which == PED_TRAKT_MY ? "mine" : "public", nTable);
  fflush(stdout);
  return NULL;
}

static void fire(int which) {
  pthread_t t;
  pthread_mutex_lock(&lock);
  // A PENDING THREAD IS NOT A REASON TO REFUSE. `geracao` already invalidates its
  // result on return: refusing here would leave the screen stuck on the previous
  // result if the person switched tabs during a slow request.
  request = which;
  gen++;
  nTable = 0;
  notice[0] = 0;
  threadLive = 1;
  if (pthread_create(&t, NULL, threadLists, NULL) != 0) threadLive = 0;
  else pthread_detach(t);
  pthread_mutex_unlock(&lock);
}

void lst_request(int source2) {
  pthread_mutex_lock(&lock);
  notice[0] = 0; nTable = 0; gen++;
  pthread_mutex_unlock(&lock);
  if (source2 == LST_NUVIO)      { buildNuvio(); return; }
  if (source2 == LST_SIMKL)      { buildSimkl(); return; }
  fire(PED_TRAKT_MY);
}

void lst_fetch(const char *term) {
  pthread_mutex_lock(&lock);
  snprintf(termSearch, sizeof termSearch, "%s", term ? term : "");
  pthread_mutex_unlock(&lock);
  fire(PED_TRAKT_SEARCH);
}

void lst_request_pinned(void) {
  pthread_mutex_lock(&lock);
  notice[0] = 0; gen++;
  pthread_mutex_unlock(&lock);
  buildPinned();
}

int lst_loading(void) {
  int v;
  pthread_mutex_lock(&lock); v = threadLive; pthread_mutex_unlock(&lock);
  return v;
}
int lst_n(void) {
  int v;
  pthread_mutex_lock(&lock); v = nTable; pthread_mutex_unlock(&lock);
  return v;
}
// COPY, not a pointer into the table: the network thread swaps the whole `tabela` under
// the lock, and a raw pointer would live until the next batch arrived in the middle of a
// frame. The ring of four exists because `lst_list(0)` and `lst_list(1)` in the
// SAME expression are normal for whoever draws and compares two lists — with a
// single slot, both pointers would point to the second one. It is not theory: it is what
// the test caught. The value is valid until the FIFTH following call.
const LstList *lst_list(int i) {
  static LstList ring[4];
  static int turn;
  const LstList *r = NULL;
  pthread_mutex_lock(&lock);
  if (i >= 0 && i < nTable) {
    ring[turn] = table[i];
    r = &ring[turn];
    turn = (turn + 1) & 3;
  }
  pthread_mutex_unlock(&lock);
  return r;
}
const char *lst_notice(void) {
  static char copy[160];
  pthread_mutex_lock(&lock);
  snprintf(copy, sizeof copy, "%s", notice);
  pthread_mutex_unlock(&lock);
  return copy;
}

// ------------------------------------------------------------ list items

static pthread_mutex_t itLock = PTHREAD_MUTEX_INITIALIZER;
static CatItem  items[LST_ITEMS_MAX];
static int      nItems, itThreadLive, itSimkl;
static unsigned itGen;
static char     itState[16], itMedia[8];

static void *threadSimkl(void *u) {
  char url[500], cid[200], name_str[120], aut[400];
  const char *cab[4];
  char *body_text;
  CatItem batch[LST_ITEMS_MAX];
  int n = 0, series2;
  unsigned my2;
  char state[16], media[8];
  (void)u;
  pthread_mutex_lock(&itLock);
  my2 = itGen;
  snprintf(state, sizeof state, "%s", itState);
  snprintf(media, sizeof media, "%s", itMedia);
  pthread_mutex_unlock(&itLock);
  series2 = !strcasecmp(media, "TV");

  cloud_url_escape(cloud_simkl_client(), cid, sizeof cid);
  cloud_url_escape(cloud_simkl_app()[0] ? cloud_simkl_app() : "nuvio", name_str, sizeof name_str);
  snprintf(url, sizeof url,
           "https://api.simkl.com/sync/all-items/%s/%s"
           "?client_id=%s&app-name=%s&app-version=1.0.1&extended=full",
           series2 ? "shows" : "movies", state, cid, name_str);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", simkl_auth_token());
  cab[0] = aut; cab[1] = "Accept: application/json";
  cab[2] = "User-Agent: BetterNuvio/1.0"; cab[3] = NULL;
  body_text = net_download_with(url, 20, cab);
  if (body_text) {
    n = lst_read_simkl_items(body_text, series2, batch, LST_ITEMS_MAX);
    free(body_text);
  }
  // Art through metahub (and Cinemeta only for text), in batch and by imdb — the
  // same path as "Continuar assistindo", with no Trakt credential.
  if (n) n = trakt_decorate_batch(batch, n);
  pthread_mutex_lock(&itLock);
  if (my2 == itGen) {
    memcpy(items, batch, sizeof(CatItem) * (size_t)n);
    nItems = n;
  }
  itThreadLive = 0;
  pthread_mutex_unlock(&itLock);
  printf("[lists] simkl %s/%s: %d\n", series2 ? "shows" : "movies", state, n);
  fflush(stdout);
  return NULL;
}

void lst_open(const LstList *l, const char *media) {
  ColSource s;
  if (!l) return;
  pthread_mutex_lock(&itLock);
  nItems = 0; itGen++;
  itSimkl = (l->source2 == LST_SIMKL);
  snprintf(itState, sizeof itState, "%s", l->state);
  snprintf(itMedia, sizeof itMedia, "%s", media && media[0] ? media : l->media);
  pthread_mutex_unlock(&itLock);

  if (l->source2 == LST_SIMKL) {
    pthread_t t;
    pthread_mutex_lock(&itLock);
    if (itThreadLive) { pthread_mutex_unlock(&itLock); return; }
    itThreadLive = 1;
    if (pthread_create(&t, NULL, threadSimkl, NULL) != 0) itThreadLive = 0;
    else pthread_detach(t);
    pthread_mutex_unlock(&itLock);
    return;
  }

  memset(&s, 0, sizeof s);
  if (l->source2 == LST_TRAKT) {
    snprintf(s.prov, sizeof s.prov, "trakt");
    s.traktList = l->traktId;
    snprintf(s.title, sizeof s.title, "%s", l->title_text);
    snprintf(s.media, sizeof s.media, "%s", media && media[0] ? media : l->media);
    snprintf(s.sort, sizeof s.sort, "rank");
    snprintf(s.order, sizeof s.order, "asc");
    desc_see_all_source(&s);
    return;
  }
  // NUVIO: the folder already has its sources. The first is the one the collection screen
  // (see_all.c) would also open — same rule, same result.
  { int i;
    for (i = 0; i < col_n(); i++) {
      const ColFolder *f = col_folder(i);
      if (!f || strcmp(f->id, l->colId) || !f->nSources) continue;
      if (f->sources[0].prov[0]) desc_see_all_source(&f->sources[0]);
      else desc_see_all_filter(f->sources[0].base, f->sources[0].type,
                               f->sources[0].catId, f->sources[0].genre);
      return;
    } }
}

int lst_items_n(void) {
  int v;
  pthread_mutex_lock(&itLock);
  v = itSimkl ? nItems : -1;
  pthread_mutex_unlock(&itLock);
  return v >= 0 ? v : desc_see_all_n();
}

int lst_item(int i, CatItem *dst) {
  int simkl, ok = 0;
  pthread_mutex_lock(&itLock);
  simkl = itSimkl;
  if (simkl && dst && i >= 0 && i < nItems) { *dst = items[i]; ok = 1; }
  pthread_mutex_unlock(&itLock);
  if (simkl) return ok;
  return desc_see_all_item(i, dst);
}

int lst_items_loading(void) {
  int v;
  pthread_mutex_lock(&itLock);
  v = itSimkl ? itThreadLive : -1;
  pthread_mutex_unlock(&itLock);
  return v >= 0 ? v : desc_see_all_loading();
}

int lst_items_error(void) {
  int simkl;
  pthread_mutex_lock(&itLock);
  simkl = itSimkl;
  pthread_mutex_unlock(&itLock);
  return !simkl && desc_see_all_error();
}

void lst_items_more(void) {
  int simkl;
  pthread_mutex_lock(&itLock);
  simkl = itSimkl;
  pthread_mutex_unlock(&itLock);
  if (!simkl) desc_see_all_more();
}
