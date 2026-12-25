#include "backup.h"
#include "data.h"
#include "seal.h"
#include "session.h"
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

#define MARK      "setup-of.txt"         // whose setup this folder holds
#define FIRST_MS  45000u
#define EACH_MS   30000u
#define ONE_MAX   (256 * 1024)           // no choice of a person is this big
#define ALL_MAX   (4 * 1024 * 1024)
#define HEADER    "roroflix setup 1"

static const char *const KEEP[] = {
  "ajustes.txt", "ajustes-locais.txt", "player.txt", "abertura-som.txt", "pip-modo.txt",
  "trakt-p[0-9]*.txt", "simkl-p[0-9]*.txt", "seekr-*-key.txt",
  "stalker-p[0-9]*.txt", "xtream-p[0-9]*.txt", "plugins-*-p[0-9]*.txt",
  "fileirasui*.txt", "bibliotecaui*.txt", "listas*.txt", "arte-escolhida-p*.txt",
  "fila-p*.txt", "salvos.txt", "saved-removed.txt", "buscas*.txt",
  "guia-fav.txt", "guia-modo.txt", "guia-preview.txt", "guia-lembretes-p*.txt",
  "lembretes*.txt", "restricao-p*.txt", "fontepref-p*.txt",
  "legpref-p*.txt", "legmemo-p*.txt", "serieaud-*.txt",
  "vitrine-regiao.txt", "vitrine-meus-servicos.txt",
  // What was already announced: without these the bell would say all of it again.
  "streaming-filmes.txt", "avisos-vistos.txt",
  "legdica.txt", "telemetria-perguntado.txt", "recomendacoes-aparecer.txt",
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static int threadLive, running, usbToo;
static long back;
static BackupState state;
static char account[96];                 // "" = nobody: nothing is copied
static unsigned long long seen, saved;   // what the folder looked like last time, and in the copy
static Uint32 next;

int backup_keeps(const char *name) {
  if (!name || strchr(name, '/')) return 0;
  for (size_t i = 0; i < sizeof KEEP / sizeof *KEEP; i++) if (!fnmatch(KEEP[i], name, 0)) return 1;
  return 0;
}

// --- where ---------------------------------------------------------------------
typedef struct { char path[300]; BackupState kind; } Place;

// The folders a copy may be in, best first.
static int places(Place *p, int max) {
  const char *test = getenv("NV_BACKUP_DIR");
  glob_t g;
  int n = 0;
  snprintf(p[n].path, sizeof p[n].path, "%s/roroflix", test && test[0] ? test : "/media/internal");
  p[n++].kind = BACKUP_TV;
  if (test && test[0]) return n;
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

static char *openCopy(const char *folder, const char *who, const char *kind, size_t *n) {
  char name[17], path[400];
  size_t m = 0;
  unsigned char *b, *t = NULL;
  seal_name(who, name);
  snprintf(path, sizeof path, "%s/%s.%s", folder, name, kind);
  if ((b = readAll(path, ALL_MAX + 4096, &m))) { t = unseal(who, b, m, n); free(b); }
  return (char *)t;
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
  b = seal(who, text, n, &m);
  ok = b && fwrite(b, 1, m, f) == m && !fflush(f) && !fsync(fileno(f));
  if (fclose(f)) ok = 0;
  free(b);
  if (!ok) { remove(tmp); return 0; }
  rename(path, old);                     // the one before stays, in case the power goes now
  return !rename(tmp, path);
}

// --- keeping it ------------------------------------------------------------------
static void *work(void *asked) {
  static char names[200][128];           // one thread at a time
  char who[96];
  unsigned long long look = 0, before, inCopy;
  Place place[8];
  int n, np, usb, done = 0;
  size_t size = 0, was = 0;
  char *text, *old;

  pthread_mutex_lock(&lock);
  snprintf(who, sizeof who, "%s", account);
  before = seen; inCopy = saved; usb = usbToo;
  pthread_mutex_unlock(&lock);

  n = who[0] ? list(names, 200, &look) : -1;
  // A file that is still changing is left for the next round, unless the person is waiting.
  if (n < 0 || (!asked && (look == inCopy || look != before))) goto end;
  if (!(text = pack(names, n, (long)time(NULL), &size))) goto end;
  np = places(place, 8);
  for (int i = 0; i < np && !done; i++) {
    char inside[340];
    // Somebody's stick is only written to when asked, or when a copy is on it already.
    snprintf(inside, sizeof inside, "%s/.", place[i].path);
    if (place[i].kind == BACKUP_USB && !usb && access(inside, F_OK)) continue;
    old = openCopy(place[i].path, who, "copy", &was);
    if (old && equal(old, was, text, size) && !asked) done = 1;
    else done = writeCopy(place[i].path, who, text, size);
    if (old) { memset(old, 0, was); free(old); }
    if (done) {
      pthread_mutex_lock(&lock);
      if (!strcmp(account, who)) { state = place[i].kind; saved = look; }
      pthread_mutex_unlock(&lock);
      printf("[backup] %d files, %zu bytes, %s\n", n, size, place[i].kind == BACKUP_USB ? "on a USB stick" : "on the TV");
    }
  }
  if (!done) {
    pthread_mutex_lock(&lock);
    if (!strcmp(account, who)) { state = BACKUP_NOWHERE; saved = look; }   // again when something changes
    pthread_mutex_unlock(&lock);
    printf("[backup] no place accepts a copy\n");
  }
  fflush(stdout);
  memset(text, 0, size);
  free(text);
end:
  pthread_mutex_lock(&lock);
  seen = look; running = 0; next = SDL_GetTicks() + EACH_MS;
  pthread_mutex_unlock(&lock);
  return NULL;
}

void backup_wait(void) {
  if (threadLive) { pthread_join(thread, NULL); threadLive = 0; }
}

static void run(int asked) {
  int busy;
  pthread_mutex_lock(&lock);
  busy = running || !account[0];
  if (!busy) running = 1;
  pthread_mutex_unlock(&lock);
  if (busy) return;
  backup_wait();                         // it has ended: this only gives its memory back
  if (!pthread_create(&thread, NULL, work, asked ? (void *)1 : NULL)) threadLive = 1;
  else { pthread_mutex_lock(&lock); running = 0; pthread_mutex_unlock(&lock); }
}

static void begin(const char *who) {
  char name[17];
  seal_name(who, name);
  data_write(MARK, name);
  pthread_mutex_lock(&lock);
  snprintf(account, sizeof account, "%s", who);
  state = belongs() ? BACKUP_WAITING : BACKUP_ABSENT;
  if (state == BACKUP_ABSENT) account[0] = 0;
  seen = saved = 0;
  next = SDL_GetTicks() + FIRST_MS;
  pthread_mutex_unlock(&lock);
}

void backup_start(void) {
  const char *who = session_user();
  if (who && who[0]) begin(who);
}

void backup_step(unsigned now) {
  int due;
  pthread_mutex_lock(&lock);
  due = account[0] && !running && (Sint32)(now - next) >= 0;
  pthread_mutex_unlock(&lock);
  if (due) run(0);
}

void backup_now(void) {
  pthread_mutex_lock(&lock); usbToo = 1; pthread_mutex_unlock(&lock);
  run(1);
}

// --- bringing it back -------------------------------------------------------------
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

int backup_restore(void) {
  const char *who = session_user();
  char name[17], *mark, *best = NULL;
  size_t size = 0;
  Place place[8];
  int files = 0, np;
  if (!who || !who[0]) return 0;
  seal_name(who, name);
  mark = data_read(MARK);
  if (!belongs() || (mark && !strncmp(mark, name, 16))) { free(mark); begin(who); return 0; }
  free(mark);
  np = places(place, 8);
  // The newest that opens: the one before the last counts when the last was cut short.
  for (int i = 0; i < np; i++) for (int k = 0; k < 2; k++) {
    size_t n = 0;
    char *t = openCopy(place[i].path, who, k ? "before" : "copy", &n);
    if (t && timeOf(t) > (best ? timeOf(best) : 0)) { free(best); best = t; size = n; }
    else free(t);
  }
  if (best) { files = unpack(best, size); memset(best, 0, size); free(best); }
  begin(who);
  back = files ? (long)time(NULL) : 0;
  printf("[backup] a new installation: %d files came back\n", files); fflush(stdout);
  return files;
}

void backup_forget(void) {
  const char *who = session_user();
  Place place[8];
  char name[17], path[400];
  int np;
  pthread_mutex_lock(&lock);
  account[0] = 0; state = BACKUP_ABSENT; back = 0; usbToo = 0;
  pthread_mutex_unlock(&lock);
  backup_wait();
  data_erase(MARK);
  if (!who || !who[0]) return;
  seal_name(who, name);
  np = places(place, 8);
  for (int i = 0; i < np; i++) {
    static const char *const KINDS[] = { "copy", "before", "new" };
    for (int k = 0; k < 3; k++) { snprintf(path, sizeof path, "%s/%s.%s", place[i].path, name, KINDS[k]); remove(path); }
    rmdir(place[i].path);                // only goes when nobody else's is in it
  }
}

BackupState backup_state(void) { pthread_mutex_lock(&lock); BackupState s = state; pthread_mutex_unlock(&lock); return s; }
int  backup_busy(void)      { pthread_mutex_lock(&lock); int r = running; pthread_mutex_unlock(&lock); return r; }
long backup_came_back(void) { return back; }
