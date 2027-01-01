#include "backup.h"
#include "data.h"
#include "seal.h"
#include "session.h"
#include "tvstore.h"
#include <SDL2/SDL.h>
#include <dirent.h>
#include <fnmatch.h>
#include <glob.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define MARK      "setup-of.txt"         // whose setup this folder holds, and "<place> <time>" of its copy
#define TO_FORGET "setup-forget.txt"     // signed out: whose copy must still go, and is it in the database?
#define FIRST_MS  45000u
#define EACH_MS   30000u
#define AGAIN_MS  (10u * 60u * 1000u)    // after no place took it
#define LOOK_MS   25000u                 // the longest a first sign-in waits for the database
#define ONE_MAX   (256 * 1024)           // no choice of a person is this big
#define ALL_MAX   (4 * 1024 * 1024)
#define HEADER    "roroflix setup 1"
#define PRESSED   "RFZ1"                 // then the size as 8 hex digits, then zlib's bytes

static const char *const KEEP[] = {
  "ajustes.txt", "ajustes-locais.txt", "player.txt", "abertura-som.txt", "pip-modo.txt",
  "trakt-p[0-9]*.txt", "simkl-p[0-9]*.txt", "seekr-*-key.txt",
  "stalker-p[0-9]*.txt", "xtream-p[0-9]*.txt", "plugins-*-p[0-9]*.txt",
  "fileirasui*.txt", "bibliotecaui*.txt", "listas*.txt", "arte-escolhida-p*.txt",
  "fila-p*.txt", "salvos.txt", "saved-removed.txt", "buscas*.txt",
  "guia-fav.txt", "guia-modo.txt", "guia-preview.txt", "guia-lembretes-p*.txt",
  "live-sources-p*.txt", "live-tv-p*.txt", "live-guide-p*.txt", "nord.txt", "servers.txt",
  "dropped-p*.txt", "lembretes*.txt", "restricao-p*.txt", "fontepref-p*.txt",
  "legpref-p*.txt", "legmemo-p*.txt", "serieaud-*.txt",
  "vitrine-regiao.txt", "vitrine-meus-servicos.txt",
  // What was already announced: without these the bell would say all of it again.
  "streaming-filmes.txt", "avisos-vistos.txt",
  "legdica.txt", "telemetria-perguntado.txt", "recomendacoes-aparecer.txt",
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static int threadLive, running, usbToo;
static long back, when;                  // `when`: the time of the newest copy
static int said = -1;                    // what came of the last OK in Settings, and when
static Uint32 saidAt;
static BackupState state;
static char account[96];                 // "" = nobody: nothing is copied
static unsigned long long seen, saved;   // what the folder looked like last time, and in the copy
static unsigned long long inStore;       // the setup the database holds, as far as this run knows
static int storeHas;                     // ... and whether it was ever given one, by this installation
static Uint32 next;
static int looking;                      // 1 = the database is being read, 2 = it was
static int missed, late;                 // it may still hold what this installation lacks; files that came after
static char *found;                      // ... and answered

int backup_keeps(const char *name) {
  if (!name || strchr(name, '/')) return 0;
  for (size_t i = 0; i < sizeof KEEP / sizeof *KEEP; i++) if (!fnmatch(KEEP[i], name, 0)) return 1;
  return 0;
}

// --- where ---------------------------------------------------------------------
typedef struct { char path[300]; BackupState kind; } Place;   // no path: the TV's database

// Where a copy may be, best first.
static int places(Place *p, int max) {
  const char *test = getenv("NV_BACKUP_DIR");
  glob_t g;
  int n = 0;
  snprintf(p[n].path, sizeof p[n].path, "%s/roroflix", test && test[0] ? test : "/media/internal");
  p[n++].kind = BACKUP_TV;
  p[n].path[0] = 0; p[n++].kind = BACKUP_TV;
  if (!glob("/tmp/usb/*/*", GLOB_ONLYDIR, NULL, &g)) {
    for (size_t i = 0; i < g.gl_pathc && n < max; i++) {
      snprintf(p[n].path, sizeof p[n].path, "%s/roroflix", g.gl_pathv[i]);
      p[n++].kind = BACKUP_USB;
    }
    globfree(&g);
  }
  return n;
}

// A TV that deletes this app has a folder for apps like it.
static int belongs(void) { return getenv("NV_BACKUP_DIR") || !access("/media/developer", F_OK); }

// --- what ----------------------------------------------------------------------
static int byName(const void *a, const void *b) { return strcmp(a, b); }

// The files there are, in order, and a number that changes when one of them does.
static int list(char (*names)[128], int max, unsigned long long *look) {
  DIR *d = opendir(data_dir());
  struct dirent *e;
  int n = 0;
  unsigned long long h = 1469598103934665603ULL;
  if (!d) return -1;
  while ((e = readdir(d)) && n < max)
    if (strlen(e->d_name) < sizeof *names && backup_keeps(e->d_name)) snprintf(names[n++], sizeof *names, "%s", e->d_name);
  closedir(d);
  qsort(names, (size_t)n, sizeof *names, byName);
  for (int i = 0; i < n; i++) {
    char path[700], line[260];
    struct stat st;
    if (!data_path(path, sizeof path, names[i]) || stat(path, &st)) continue;
    snprintf(line, sizeof line, "%s %lld %lld.%09ld\n", names[i], (long long)st.st_size, (long long)st.st_mtim.tv_sec, (long)st.st_mtim.tv_nsec);
    for (const char *p = line; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211ULL; }
  }
  *look = h ? h : 1;
  return n;
}

static unsigned char *readAll(const char *path, size_t max, size_t *n) {
  FILE *f = fopen(path, "rb");
  struct stat st;
  unsigned char *b = NULL;
  if (!f) return NULL;
  if (!fstat(fileno(f), &st) && S_ISREG(st.st_mode) && (size_t)st.st_size <= max && (b = malloc((size_t)st.st_size + 1))) {
    *n = fread(b, 1, (size_t)st.st_size, f);
    b[*n] = 0;
  }
  fclose(f);
  return b;
}

// "roroflix setup 1 <time>", then each file as "<name> <size>", its bytes and a line break.
static char *pack(char (*names)[128], int n, long now, size_t *size) {
  size_t cap = 4096, k;
  char *t = malloc(cap);
  if (!t) return NULL;
  k = (size_t)snprintf(t, cap, HEADER " %ld\n", now);
  for (int i = 0; i < n; i++) {
    char path[700], *more;
    size_t len = 0;
    unsigned char *b = data_path(path, sizeof path, names[i]) ? readAll(path, ONE_MAX, &len) : NULL;
    if (!b) continue;
    if (k + len > ALL_MAX) { free(b); break; }
    if (k + len + 200 > cap) {
      cap = (k + len + 200) * 2;
      if (!(more = realloc(t, cap))) { free(b); free(t); return NULL; }
      t = more;
    }
    k += (size_t)snprintf(t + k, cap - k, "%s %zu\n", names[i], len);
    memcpy(t + k, b, len); k += len; t[k++] = '\n';
    free(b);
  }
  *size = k;
  return t;
}

// The same setup as another copy, whatever its time?
static int equal(const char *a, size_t na, const char *b, size_t nb) {
  const char *x = memchr(a, '\n', na), *y = memchr(b, '\n', nb);
  return x && y && a + na - x == b + nb - y && !memcmp(x, y, (size_t)(a + na - x));
}

static long timeOf(const char *t) {
  long v = 0;
  return t && sscanf(t, HEADER " %ld\n", &v) == 1 ? v : 0;
}

static unsigned long long numberOf(const char *t, size_t n) {
  const char *p = memchr(t, '\n', n);
  unsigned long long h = 1469598103934665603ULL;
  for (; p && p < t + n; p++) { h ^= (unsigned char)*p; h *= 1099511628211ULL; }
  return h ? h : 1;
}

// Pressed, then sealed: the TV's database gives an app little room.
static unsigned char *shut(const char *who, const char *text, size_t n, size_t *m) {
  uLongf k = compressBound((uLong)n);
  unsigned char *z = malloc(k + 13), *b = NULL;
  if (!z) return NULL;
  snprintf((char *)z, 13, PRESSED "%08x", (unsigned)n);
  if (compress2(z + 12, &k, (const Bytef *)text, (uLong)n, 9) == Z_OK) b = seal(who, z, k + 12, m);
  memset(z, 0, k + 12);
  free(z);
  return b;
}

static char *openUp(const char *who, const unsigned char *b, size_t m, size_t *n) {
  unsigned char *z = unseal(who, b, m, n);
  unsigned size = 0;
  uLongf k;
  char *t = NULL;
  if (!z || *n < 12 || memcmp(z, PRESSED, 4)) return (char *)z;     // 2.8 did not press them
  if (sscanf((char *)z + 4, "%8x", &size) == 1 && size <= ALL_MAX + ONE_MAX && (t = malloc((size_t)size + 1))) {
    k = size;
    if (uncompress((Bytef *)t, &k, z + 12, (uLong)(*n - 12)) != Z_OK || k != size) { free(t); t = NULL; }
    else { t[size] = 0; *n = size; }
  }
  free(z);
  return t;
}

// Of what the database answered, the one this person can open.
static char *fromStore(const char *answer, const char *who, size_t *n) {
  char name[17], own[17], *t = NULL;
  unsigned char *b;
  size_t m;
  seal_name(who, own);
  for (const char *at = answer; at && tvstore_copy(&at, name, &b, &m);) {
    if (b && !strcmp(name, own) && !t) t = openUp(who, b, m, n);
    free(b);
  }
  return t;
}

static char *openCopy(const char *folder, const char *who, const char *kind, size_t *n) {
  char name[17], path[400];
  size_t m = 0;
  unsigned char *b;
  char *t = NULL;
  seal_name(who, name);
  snprintf(path, sizeof path, "%s/%s.%s", folder, name, kind);
  if ((b = readAll(path, ALL_MAX + 4096, &m))) { t = openUp(who, b, m, n); free(b); }
  return t;
}

static int writeCopy(const char *folder, const char *who, const char *text, size_t n) {
  char name[17], path[400], old[400], tmp[400];
  size_t m = 0;
  unsigned char *b;
  FILE *f;
  int ok;
  seal_name(who, name);
  snprintf(path, sizeof path, "%s/%s.copy", folder, name);
  snprintf(old, sizeof old, "%s/%s.before", folder, name);
  snprintf(tmp, sizeof tmp, "%s/%s.new", folder, name);
  mkdir(folder, 0700);
  if (!(f = fopen(tmp, "wb"))) return 0;
  b = shut(who, text, n, &m);
  ok = b && fwrite(b, 1, m, f) == m && !fflush(f) && !fsync(fileno(f));
  if (fclose(f)) ok = 0;
  free(b);
  if (!ok) { remove(tmp); return 0; }
  rename(path, old);                     // the one before stays, in case the power goes now
  return !rename(tmp, path);
}

static int unpack(const char *t, size_t n) {
  const char *p = memchr(t, '\n', n), *end = t + n;
  int files = 0;
  if (!p || !timeOf(t)) return 0;
  for (p++; p < end;) {
    char name[128];
    size_t size = 0;
    int skip = 0;
    if (sscanf(p, "%127s %zu%n", name, &size, &skip) != 2 || p[skip] != '\n') break;
    p += skip + 1;
    if (size >= (size_t)(end - p) || p[size] != '\n') break;
    if (backup_keeps(name)) {
      char *one = malloc(size + 1);
      if (!one) break;
      memcpy(one, p, size); one[size] = 0;
      files += data_write(name, one);
      free(one);
    }
    p += size + 1;
  }
  return files;
}

// The copy of somebody who signed out goes from every place. What can't be reached now is
// tried again before anything else is kept or read.
static void forgetNow(void) {
  static const char *const KINDS[] = { "copy", "before", "new" };
  char *name = data_read(TO_FORGET), path[400];
  Place place[8];
  int np, there, left = 0;
  if (!name || strlen(name) < 16) { free(name); return; }
  there = !strncmp(name + 16, " 1", 2);  // not every TV has a database for apps
  name[16] = 0;
  np = places(place, 8);
  for (int i = 0; i < np; i++) {
    if (!place[i].path[0]) { left = !tvstore_forget(name) && there; continue; }
    for (int k = 0; k < 3; k++) { snprintf(path, sizeof path, "%s/%s.%s", place[i].path, name, KINDS[k]); remove(path); }
    rmdir(place[i].path);                // only goes when nobody else's is in it
  }
  if (!left) data_erase(TO_FORGET);
  free(name);
}

// The TV's database: 1 when it holds this text now. *at is the time of that copy when it was
// there already.
static int keepInStore(const char *who, const char *text, size_t n, int asked, long *at) {
  unsigned long long h = numberOf(text, n), had;
  unsigned char *b;
  char name[17], *t, *old = NULL;
  size_t m = 0;
  int ok, first;
  pthread_mutex_lock(&lock); had = inStore; first = missed; pthread_mutex_unlock(&lock);
  if (!asked && had == h) { *at = 0; return 1; }
  seal_name(who, name);
  if (first || (!asked && !had)) {
    if (!(t = tvstore_load(name))) return 0;
    old = fromStore(t, who, &m);
    free(t);
  }
  ok = old && equal(old, m, text, n);
  // The setup of before the reinstall, which nobody could read at the sign-in: it comes back
  // now, instead of being replaced by the empty one.
  if (first && old && !ok) {
    int files = unpack(old, m);
    ok = 1; h = 0;
    pthread_mutex_lock(&lock); late = files; back = (long)time(NULL); pthread_mutex_unlock(&lock);
    printf("[backup] late: %d files came back\n", files);
  }
  if (ok) *at = timeOf(old);
  if (old) { memset(old, 0, m); free(old); }
  if (!ok && (b = shut(who, text, n, &m))) { ok = tvstore_save(name, b, m); free(b); }
  pthread_mutex_lock(&lock); inStore = ok ? h : 0; if (ok) { missed = 0; storeHas = 1; } pthread_mutex_unlock(&lock);
  return ok;
}

// --- keeping it ------------------------------------------------------------------
static void remember(const char *who) {  // so that the next start knows without asking around
  char name[17], t[80];
  seal_name(who, name);
  pthread_mutex_lock(&lock);
  snprintf(t, sizeof t, "%s\n%d %ld\n", name, state == BACKUP_USB ? 2 : state != BACKUP_TV ? 0 : storeHas ? 3 : 1, when);
  pthread_mutex_unlock(&lock);
  data_write(MARK, t);
}

static void *work(void *asked) {
  static char names[200][128];           // one thread at a time
  char who[96];
  unsigned long long look = 0, before, inCopy;
  Place place[8];
  int n, np, usb, done = 0, tried = 0;
  long now = (long)time(NULL), at = now;
  size_t size = 0, was = 0;
  char *text, *old;

  pthread_mutex_lock(&lock);
  snprintf(who, sizeof who, "%s", account);
  before = seen; inCopy = saved; usb = usbToo;
  pthread_mutex_unlock(&lock);

  n = who[0] ? list(names, 200, &look) : -1;
  // A file that is still changing is left for the next round, unless the person is waiting.
  if (n < 0 || (!asked && (look == inCopy || look != before))) goto end;
  if (!(text = pack(names, n, now, &size))) goto end;
  tried = 1;
  forgetNow();
  np = places(place, 8);
  for (int i = 0; i < np && !done; i++) {
    char inside[340];
    if (!place[i].path[0]) {
      done = keepInStore(who, text, size, asked != NULL, &at);
    } else {
      // Somebody's stick is only written to when asked, or when a copy is on it already.
      snprintf(inside, sizeof inside, "%s/.", place[i].path);
      if (place[i].kind == BACKUP_USB && !usb && access(inside, F_OK)) continue;
      old = openCopy(place[i].path, who, "copy", &was);
      if (old && equal(old, was, text, size) && !asked) { done = 1; at = timeOf(old); }
      else done = writeCopy(place[i].path, who, text, size);
      if (old) { memset(old, 0, was); free(old); }
    }
    if (done) {
      pthread_mutex_lock(&lock);
      if (!strcmp(account, who)) { state = place[i].kind; saved = look; if (at) when = at; }
      pthread_mutex_unlock(&lock);
      printf("[backup] %d files, %zu bytes, %s\n", n, size, place[i].kind == BACKUP_USB ? "on a USB stick"
             : place[i].path[0] ? "on the TV" : "in the TV's database");
    }
  }
  if (!done) {
    pthread_mutex_lock(&lock);
    if (!strcmp(account, who)) { state = BACKUP_NOWHERE; when = 0; }
    pthread_mutex_unlock(&lock);
    printf("[backup] no place accepts a copy\n");
  }
  fflush(stdout);
  memset(text, 0, size);
  free(text);
end:
  pthread_mutex_lock(&lock);
  // Signed out meanwhile: this copy goes with the others, and nothing of it is written down.
  if (tried && !strcmp(account, who)) { pthread_mutex_unlock(&lock); remember(who); pthread_mutex_lock(&lock); }
  if (asked) { said = done; saidAt = SDL_GetTicks(); }
  seen = look; running = 0; next = SDL_GetTicks() + (tried && !done ? AGAIN_MS : EACH_MS);
  pthread_mutex_unlock(&lock);
  return NULL;
}

void backup_wait(void) {
  // Not for good: the TV's database may take its time, and the app's service finishes alone.
  for (int i = 0; i < 400 && backup_busy(); i++) SDL_Delay(10);
  if (threadLive && !backup_busy()) { pthread_join(thread, NULL); threadLive = 0; }
}

static void run(int asked) {
  int busy;
  pthread_mutex_lock(&lock);
  busy = running || !account[0];
  if (!busy) running = 1;
  pthread_mutex_unlock(&lock);
  if (busy) return;
  if (threadLive) { pthread_join(thread, NULL); threadLive = 0; }   // it has ended: this only gives its memory back
  if (!pthread_create(&thread, NULL, work, asked ? (void *)1 : NULL)) threadLive = 1;
  else { pthread_mutex_lock(&lock); running = 0; pthread_mutex_unlock(&lock); }
}

static void begin(const char *who) {
  char name[17], *mark = data_read(MARK);
  int kind = 0;
  long t = 0;
  seal_name(who, name);
  if (!mark || strncmp(mark, name, 16) || sscanf(mark + 16, "%d %ld", &kind, &t) != 2) kind = 0;
  free(mark);
  pthread_mutex_lock(&lock);
  snprintf(account, sizeof account, "%s", who);
  state = !belongs() ? BACKUP_ABSENT : kind == 2 ? BACKUP_USB : kind ? BACKUP_TV : BACKUP_WAITING;
  when = kind ? t : 0; said = -1;
  if (state == BACKUP_ABSENT) account[0] = 0;
  seen = saved = inStore = 0;
  storeHas = kind == 3;
  missed = !kind;                        // never copied from here: what the database has is from before
  next = SDL_GetTicks() + FIRST_MS;
  pthread_mutex_unlock(&lock);
  remember(who);
}

void backup_start(void) {
  const char *who = session_user();
  if (who && who[0]) begin(who);
}

int backup_step(unsigned now) {
  int due, came;
  pthread_mutex_lock(&lock);
  due = account[0] && !running && (Sint32)(now - next) >= 0;
  came = late; late = 0;
  pthread_mutex_unlock(&lock);
  if (due) run(0);
  return came > 0;
}

void backup_now(void) {
  pthread_mutex_lock(&lock); usbToo = 1; pthread_mutex_unlock(&lock);
  run(1);
}

// --- bringing it back -------------------------------------------------------------
// The database takes seconds to answer, so it is asked while the sign-in screen is up.
static void *lookWork(void *u) {
  char *t;
  (void)u;
  while (backup_busy()) SDL_Delay(50);
  forgetNow();
  if (!(t = tvstore_load(NULL))) { SDL_Delay(1500); t = tvstore_load(NULL); }
  pthread_mutex_lock(&lock);
  free(found); found = t; looking = 2;
  pthread_mutex_unlock(&lock);
  return NULL;
}

void backup_look(void) {
  pthread_t t;
  int go;
  if (!belongs()) return;
  pthread_mutex_lock(&lock);
  go = looking != 1;
  if (go) looking = 1;
  pthread_mutex_unlock(&lock);
  if (!go) return;
  if (!pthread_create(&t, NULL, lookWork, NULL)) pthread_detach(t);
  else { pthread_mutex_lock(&lock); looking = 0; pthread_mutex_unlock(&lock); }
}

// What it found, freed by the caller; NULL when it didn't answer. Whoever signs in within a
// second waits here.
static char *looked(void) {
  Uint32 start = SDL_GetTicks();
  char *t = NULL;
  for (;;) {
    int s;
    pthread_mutex_lock(&lock);
    s = looking;
    if (s == 2) { t = found; found = NULL; looking = 0; }
    pthread_mutex_unlock(&lock);
    if (s != 1 || SDL_GetTicks() - start > LOOK_MS) return t;
    SDL_Delay(20);
  }
}

int backup_restore(void) {
  const char *who = session_user();
  char name[17], *mark, *best = NULL, *store;
  size_t size = 0;
  Place place[8];
  int files = 0, np, silent;
  if (!who || !who[0]) return 0;
  seal_name(who, name);
  mark = data_read(MARK);
  if (!belongs() || (mark && !strncmp(mark, name, 16))) { free(mark); begin(who); return 0; }
  free(mark);
  store = looked();
  np = places(place, 8);
  // The newest that opens: the one before the last counts when the last was cut short.
  for (int i = 0; i < np; i++) for (int k = 0; k < (place[i].path[0] ? 2 : 1); k++) {
    size_t n = 0;
    char *t = place[i].path[0] ? openCopy(place[i].path, who, k ? "before" : "copy", &n) : fromStore(store, who, &n);
    if (t && timeOf(t) > (best ? timeOf(best) : 0)) { free(best); best = t; size = n; }
    else free(t);
  }
  silent = !store && !best;
  free(store);
  if (best) { files = unpack(best, size); memset(best, 0, size); free(best); }
  begin(who);
  pthread_mutex_lock(&lock); missed = silent; back = files ? (long)time(NULL) : 0; pthread_mutex_unlock(&lock);
  printf("[backup] a new installation: %d files came back%s\n", files, silent ? ", the TV's database didn't answer" : ""); fflush(stdout);
  return files;
}

void backup_forget(void) {
  const char *who = session_user();
  char name[17], t[24];
  int had, there;
  pthread_mutex_lock(&lock);
  had = state != BACKUP_ABSENT; there = storeHas || running;
  account[0] = 0; state = BACKUP_ABSENT; back = when = 0; usbToo = 0; inStore = 0; said = -1;
  pthread_mutex_unlock(&lock);
  data_erase(MARK);
  if (!had || !who || !who[0]) return;
  seal_name(who, name);
  snprintf(t, sizeof t, "%s %d\n", name, there);
  data_write(TO_FORGET, t);
  backup_look();                         // forgets first, then sees what is there for the next one
}

BackupState backup_state(void) { pthread_mutex_lock(&lock); BackupState s = state; pthread_mutex_unlock(&lock); return s; }
int  backup_busy(void)      { pthread_mutex_lock(&lock); int r = running; pthread_mutex_unlock(&lock); return r; }
long backup_came_back(void) { return back; }
void backup_refusal(char *dst, unsigned size) { tvstore_why(dst, size); }
long backup_when(void)      { pthread_mutex_lock(&lock); long r = when; pthread_mutex_unlock(&lock); return r; }
int  backup_said(void) {
  pthread_mutex_lock(&lock);
  int r = said >= 0 && SDL_GetTicks() - saidAt < 60000u ? said : -1;
  pthread_mutex_unlock(&lock);
  return r;
}
