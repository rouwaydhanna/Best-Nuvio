#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pthread.h>

#if defined(__EMSCRIPTEN__) || defined(NV_DATA_TEST)
static volatile int dirty, dirtyLight;
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// PERSISTENCE ON THE TIZEN TARGET: IDBFS, and not the default file system.
//
// The file system that Emscripten mounts by default (MEMFS) lives in the page's
// memory and DIES ON EVERY RELOAD. With it the app saves the session, says
// "[dados] gravando em ...", and on the next startup has forgotten everything — the same
// silent defect that the data.h header describes for webOS, with another
// cause. Worse here than there: every forgetting forces redoing the QR login,
// and every login consumes server quota.
//
// IDBFS stores in IndexedDB, which survives reload and TV restart. It is not
// automatic: you have to mount, load ONCE at opening (syncfs(true)) and
// write back after changes (syncfs(false)).
EM_ASYNC_JS(int, nv_idbfs_clear_cache_art, (const char *point), {
  var dbName = UTF8ToString(point);
  return await new Promise(function (resolve) {
    var req;
    try { req = indexedDB.open(dbName); } catch (e) { resolve(0); return; }
    req.onerror = function () { resolve(0); };
    req.onblocked = function () { resolve(0); };
    req.onsuccess = function () {
      var db = req.result;
      if (!db.objectStoreNames || !db.objectStoreNames.contains("FILE_DATA")) {
        db.close(); resolve(0); return;
      }
      var removed = 0, tx;
      try {
        tx = db.transaction(["FILE_DATA"], "readwrite");
        var store = tx.objectStore("FILE_DATA");
        var cursorReq = store.openKeyCursor();
        cursorReq.onsuccess = function () {
          var cursor = cursorReq.result;
          if (!cursor) return;
          var path = cursor.key;
          // Literal guard for directory and file directly in cache/. This DB
          // also stores session and preferences; no other key is touched.
          if (typeof path === "string" && path.indexOf("/nuvio/cache/") === 0 &&
              path.indexOf("/", 13) < 0 && /[.](jpe?g|png|webp|gif|avif)$/i.test(path)) {
            store.delete(path); removed++;
          }
          cursor.continue();
        };
        tx.oncomplete = function () { db.close(); resolve(removed); };
        tx.onerror = tx.onabort = function () { db.close(); resolve(0); };
      } catch (e) { db.close(); resolve(0); }
    };
  });
});

EM_ASYNC_JS(int, nv_idbfs_build, (const char *point, int nArt), {
  var path_str = UTF8ToString(point);
  // Repeated failures switch the session to recovery, but never erase the
  // /nuvio database: it contains the user's account, configuration, catalog and progress.
  Module.nvRecoveryMode = !!window.__nvModeRecovery;
  if (Module.nvRecoveryMode) {
    var msg = "[arranque] recovery ativo; " + nArt +
              " legacy art file(s) removed, personal data kept";
    if (window.__nvDiag) window.__nvDiag(msg); else console.log(msg);
  }
  try {
    FS.mkdirTree(path_str);
    FS.mount(IDBFS, {}, path_str);
  } catch (e) {
    // EBUSY = already mounted (a second call is not an error).
    if (!e || e.errno !== 16) { return 0; }
  }
  return await new Promise(function (r) {
    FS.syncfs(true, function (err) { r(err ? 0 : 1); });
  });
});

// FLUSH WITHOUT WAITING FOR IndexedDB.
//
// The previous version was EM_ASYNC_JS and the main loop stayed suspended until the
// IndexedDB transaction confirmed. MEASURED in Chrome, with the account syncing
// and the home downloading art: isolated spikes of 100 ms (which is the CEILING of dt's clamp
// in main.c — the real spike is bigger) and two whole 3 s windows dropping to
// 11.7 and 15.7 FPS, against 120 FPS and a worst frame of 10 ms the rest of the time.
//
// The expensive part is NOT the file system work. FS.syncfs walks the tree, reads
// the contents of the changed files and hands everything to IndexedDB
// SYNCHRONOUSLY; only then does it wait for the transaction to confirm. That wait is most of
// the 100 ms, and it does not need to happen inside the frame — when the call
// returns, the data has already left MEMFS and is with the browser.
//
// The in-flight flag exists because two simultaneous syncfs reconcile the same
// tree against the same database: the second sees a state that the first is still
// writing.
EM_JS(void, nv_idbfs_write, (int kind), {
  Module.nvSyncEmFlight = 1;
  Module.nvSyncKind = kind;
  Module.nvSyncResult = 0;
  try {
    FS.syncfs(false, function (err) {
      Module.nvSyncEmFlight = 0;
      Module.nvSyncResult = err ? -1 : 1;
      (Module.nvSyncResults || (Module.nvSyncResults = [])).push({ result: err ? -1 : 1, kind: kind });
      if (err) {
        Module.nvSyncFailuresAttempt = (Module.nvSyncFailuresAttempt || 0) + 1;
        var lag = Math.min(30000, 500 * Math.pow(2, Math.min(6, Module.nvSyncFailuresAttempt - 1)));
        Module.nvSyncCanEm = Date.now() + lag;
        out("[dados] syncfs falhou; nova tentativa em " + lag + " ms: " + err);
      } else {
        Module.nvSyncFailuresAttempt = 0;
        Module.nvSyncCanEm = 0;
      }
    });
  } catch (e) {
    Module.nvSyncEmFlight = 0;
    Module.nvSyncResult = -1;
    (Module.nvSyncResults || (Module.nvSyncResults = [])).push({ result: -1, kind: kind });
    Module.nvSyncFailuresAttempt = (Module.nvSyncFailuresAttempt || 0) + 1;
    var lag = Math.min(30000, 500 * Math.pow(2, Math.min(6, Module.nvSyncFailuresAttempt - 1)));
    Module.nvSyncCanEm = Date.now() + lag;
    out("[dados] syncfs lancou; nova tentativa em " + lag + " ms: " + e);
  }
});

EM_JS(int, nv_idbfs_em_flight, (), { return Module.nvSyncEmFlight ? 1 : 0; });
EM_JS(int, nv_idbfs_can_write, (), { return !Module.nvSyncCanEm || Date.now() >= Module.nvSyncCanEm; });
EM_JS(int, nv_idbfs_result, (), {
  var queue = Module.nvSyncResults || [], r = queue.shift();
  if (!r) return 0;
  Module.nvSyncKindResult = r.kind;
  Module.nvSyncResult = queue.length ? queue[queue.length - 1].result : 0;
  return r.result;
});

// EXIT SAFETY NET. The periodic flush covers the running app; it does not
// cover the frame that will never exist. When the page is hidden,
// requestAnimationFrame STOPS, so the main loop stops with it and the most recent
// write would stay only in MEMFS — which dies with the page. Leaving the app on the TV and
// reloading in the browser go through here, and losing the session at this point forces
// redoing the QR login.
//
// There is no way to take the C mutex from a JS event listener. The
// `ocupado` counter says how many threads are INSIDE the lock; waiting a few
// milliseconds for it is invisible on a page that is going away, and the
// alternative — a syncfs concurrent with a thread's write — is exactly the
// silent freeze described in the lock's note, below.
EM_JS(void, nv_idbfs_net_of_safety, (int *busy), {
  if (Module.nvOutArmed) return;
  Module.nvOutArmed = 1;
  var idx = busy >> 2;
  var unload = function () {
    var t = Date.now();
    while (Atomics.load(HEAP32, idx) !== 0 && Date.now() - t < 50) {}
    // There is already a flush in flight: its data has already been handed to IndexedDB
    // and starting another on top is the case the flag exists to prevent.
    if (Module.nvSyncEmFlight || Atomics.load(HEAP32, idx) !== 0) return;
    nv_idbfs_write(1);
  };
  addEventListener("pagehide", unload);
  // 'hidden' is what arrives when leaving the app on the TV; 'pagehide' may not even come.
  addEventListener("visibilitychange", function () {
    if (document.visibilityState === "hidden") unload();
  });
});

// LEAVE ONLY AFTER IndexedDB CONFIRMS (issue #120).
//
// Back on the home ended like this: app_end erased the live-session mark
// (data_erase only marks `sujo`), and main.c called
// tizen...exit() IN THE SAME TASK. No frame after that runs
// data_sync, and even the safety net above would not save it: this Emscripten
// version's FS.syncfs(false) first reads the REMOTE set through an
// IndexedDB cursor (libidbfs.js, getRemoteSet) and only then writes — all
// asynchronous. The process died before, the mark stayed in IndexedDB and the next
// opening said "the previous session did not say goodbye": the send-log
// card on EVERY startup, with the app closed the right way.
//
// Here: wait for no thread inside the lock and no flush in flight, flush,
// and only exit in the callback. 3 s cap: a TV that does not respond still closes.
// `Module.nvQuit` exists so the test can swap the TV's exit for a flag.
EM_JS(void, nv_idbfs_unload_e_quit, (int *busy), {
  var idx = busy >> 2, made_it = false;
  var quit = function () {
    if (made_it) return;
    made_it = true;
    try {
      if (Module.nvQuit) Module.nvQuit();
      else tizen.application.getCurrentApplication().exit();
    } catch (e) {}
  };
  setTimeout(quit, 3000);
  (function try() {
    if (made_it) return;
    if (Module.nvSyncEmFlight || Atomics.load(HEAP32, idx) !== 0) { setTimeout(try, 20); return; }
    Module.nvSyncEmFlight = 1;
    try {
      FS.syncfs(false, function () { Module.nvSyncEmFlight = 0; quit(); });
    } catch (e) { Module.nvSyncEmFlight = 0; quit(); }
  })();
});

// THE GOODBYE IN localStorage, and not in IDBFS (issue #120).
//
// localStorage.setItem is SYNCHRONOUS: when it returns, the value is already with the
// browser — it does not depend on a transaction that the TV may not let finish.
// Startup reads and ERASES; a clean exit writes "fim"; a hidden page writes
// "oculto" and the return to the screen erases it. In Samsung's logs with "did not
// say goodbye" no mark carried ultimo=oculto: SDL_WINDOWEVENT_HIDDEN is only
// handled on the next frame, and with the page hidden that frame does not exist.
EM_JS(void, nv_farewell_arm, (void), {
  if (Module.nvFarewellArmed) return;
  Module.nvFarewellArmed = 1;
  document.addEventListener("visibilitychange", function () {
    try {
      var v = localStorage.getItem("nv-despedida");
      if (document.visibilityState === "hidden") { if (v !== "fim") localStorage.setItem("nv-despedida", "oculto"); }
      else if (v === "oculto") localStorage.removeItem("nv-despedida");
    } catch (e) {}
  });
});

// Marked by whoever writes, consumed by data_sync in the draw loop.
//
// Flushing inside data_write would be the obvious thing and is WRONG: data_write is
// called from worker threads, and the flush has to come out of ONE place only so it
// can be grouped and counted. The main loop collects.
//
// Two flags and not one: the image cache dirties on EVERY frame while the
// home scrolls, and with a single flag it would drag the session's cadence to its
// own — or the opposite, one flush per frame, which is precisely the defect
// that this function exists to remove.
static int idbfsBuilt = 0;

// Minimum wait between two flushes of USER data. The synchronous tree
// walk costs almost the same whether one file changed or thirty, so
// grouping the burst of writes of a sync cycle (profiles, progress, addons,
// collections) into one flush trades ten walks for one. 700 ms is short
// enough that the exit safety net is almost never the only thing
// between the write and IndexedDB.
#define NV_DESC_MIN_MS   700.0
// It is the image cache's alone. Re-obtainable content does not pay a flush
// by itself; when the user writes anything, it hitches a ride.
#define NV_DESC_LIGHT_MS  15000.0
static double lastDesc;

// FILE SYSTEM LOCK, and only on the Tizen target.
//
// On webOS and on Mac each thread opens its own FILE* and the kernel sorts it out. In WASM the
// "file system" is a JavaScript data structure shared between
// the workers, and it is NOT safe across threads: two threads writing at the same time,
// or one thread writing while the main loop runs syncfs, corrupt the state.
//
// MEASURED: with the sync thread writing 169 collections and the 19 KB settings blob
// while the main loop flushed to IndexedDB, the app FROZE — the
// log stopped at 37 lines and the frame counter never printed again. There was no
// error, no exception: it just stopped.
static pthread_mutex_t dataLock = PTHREAD_MUTEX_INITIALIZER;
// How many threads are INSIDE the lock. It exists for JS, which has no way to take
// a pthread_mutex_t: it is the only way for the exit safety net to know it
// cannot call syncfs right now.
static volatile int fsBusy;
#define NV_FS_LOCK()   do { pthread_mutex_lock(&dataLock); \
                              __atomic_add_fetch(&fsBusy, 1, __ATOMIC_SEQ_CST); } while (0)
#define NV_FS_FREE()  do { __atomic_sub_fetch(&fsBusy, 1, __ATOMIC_SEQ_CST); \
                              pthread_mutex_unlock(&dataLock); } while (0)
#elif defined(NV_DATA_LOCK_TEST)
// THE SAME LOCK ON MAC, for testing: without it, locking twice on the same thread
// (data_fs_lock + data_write, which already locks inside) passes on the host and
// freezes only the Samsung — issue #113, 1.4.2 diagnosis. Here the second
// lock on the same thread aborts instead of waiting forever.
#include <errno.h>
// Set up at load time: PTHREAD_ERRORCHECK_MUTEX_INITIALIZER is a macOS extension
// (glibc only has the _NP spelling under _GNU_SOURCE), and this branch also runs in
// the Linux CI build of the tests.
static pthread_mutex_t dataLock;
__attribute__((constructor)) static void nvLockTestStart(void) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK);
  pthread_mutex_init(&dataLock, &a);
  pthread_mutexattr_destroy(&a);
}
static void nvLockTest(void) {
  if (pthread_mutex_lock(&dataLock) == EDEADLK) {
    fprintf(stderr, "[data] DOUBLE LOCK on the same thread: on Tizen this freezes the app\n");
    abort();
  }
}
#define NV_FS_LOCK()   nvLockTest()
#define NV_FS_FREE()  pthread_mutex_unlock(&dataLock)
#else
#define NV_FS_LOCK()   ((void)0)
#define NV_FS_FREE()  ((void)0)
#endif

// Outside the #ifdef: main.c prints these numbers on every target, and on webOS and
// Mac they stay at zero because there is no flush to do.
int    data_desc_n;
double data_desc_ms;
void data_desc_reset(void) { data_desc_n = 0; data_desc_ms = 0.0; }
int    data_sync_successes;
int    data_sync_failures;

#if defined(__EMSCRIPTEN__) || defined(NV_DATA_TEST)
static void data_sync_apply_result(int result, int kind) {
  if (result > 0) data_sync_successes++;
  else if (result < 0) {
    data_sync_failures++;
    if (kind == 2) dirtyLight = 1;
    else dirty = 1;
  }
}
#endif

void data_fs_lock(void)  { NV_FS_LOCK(); }
void data_fs_free(void) { NV_FS_FREE(); }

void data_mark_dirty(int light) {
#ifdef __EMSCRIPTEN__
  if (light) dirtyLight = 1; else dirty = 1;
#else
  (void)light;
#endif
}

static char dir[512];
static char clientId[64];

// Tries to create the folder and write into it. Creating is not enough: at several points of the
// device's file system the mkdir passes and the open fails afterwards, and a
// test that only looks at mkdir would pick a folder where nothing gets written.
static int serve(const char *candidate) {
  char test[600];
  FILE *f;
  if (!candidate || !*candidate) return 0;
  mkdir(candidate, 0755);   // already existing is not an error for what matters here
  snprintf(test, sizeof test, "%s/.escrita", candidate);
  f = fopen(test, "w");
  if (!f) return 0;
  if (fputs("ok\n", f) < 0) { fclose(f); return 0; }
  if (fclose(f) != 0) return 0;
  remove(test);
  return 1;
}

void data_start(const char *dirArt) {
  char home_dir[512];
  const char *env = getenv("NUVIO_DADOS");
  const char *home = getenv("HOME");
  const char *candidates[5];
  int n = 0, i;

#ifdef __EMSCRIPTEN__
  // First candidate, and not one more of the queue: in the browser all the other
  // paths exist and accept writes (MEMFS accepts everything), so any one of
  // them would "win" the probe and the write would be lost on the next reload without
  // a single log line.
  int nArt = 0;
  if (EM_ASM_INT({ return !!window.__nvModeRecovery; }))
    nArt = nv_idbfs_clear_cache_art("/nuvio");
  if (nv_idbfs_build("/nuvio", nArt)) {
    candidates[n++] = "/nuvio";
    idbfsBuilt = 1;
    nv_idbfs_net_of_safety((int *)&fsBusy);
  } else {
    // THIS LINE USED TO SCROLL OFF THE PANEL and the defect passed for something else.
    //
    // Without IDBFS nothing persists: Trakt reauthenticates on every launch, progress is not
    // saved and sync has nothing to push — the three symptoms the owner
    // reported together. And the widget runs on a file:// origin (the error traces
    // show file:///index.js), where Chromium BLOCKS IndexedDB; so this
    // is an expected failure on this target, not an accident.
    //
    // That is why the state now also goes out in the 3 s report, where it does not scroll:
    // a state like this needs to be visible all the time, not once at startup.
    printf("[data] IDBFS DID NOT MOUNT: nothing persists — Trakt, progress and sync\n"
           "        die on close. file:// origin blocks IndexedDB.\n");
  }
#endif
  if (env && *env) candidates[n++] = env;
  if (home && *home) {
    snprintf(home_dir, sizeof home_dir, "%s/.nuvio", home);
    candidates[n++] = home_dir;
  }
  // webOS developer mode's working folder. It exists and is writable on the
  // devices where this app runs today; on a retail device it may not exist, and
  // that is why it is a candidate and not an answer.
  candidates[n++] = "/media/developer/temp/nuvio";
  if (dirArt && *dirArt) candidates[n++] = dirArt;

  for (i = 0; i < n; i++) {
    if (serve(candidates[i])) {
      snprintf(dir, sizeof dir, "%s", candidates[i]);
      printf("[data] writing to %s\n", dir);
      fflush(stdout);
      return;
    }
    printf("[data] refused %s\n", candidates[i]);
  }
  dir[0] = 0;
  printf("[data] NO writable folder: session and settings won't survive "
         "the next boot\n");
  fflush(stdout);
}

const char *data_dir(void) { return dir; }

int data_mode_recovery(void) {
#ifdef __EMSCRIPTEN__
  return EM_ASM_INT({ return Module.nvRecoveryMode ? 1 : 0; });
#else
  return 0;
#endif
}

int data_sync_pending(void) {
#ifdef __EMSCRIPTEN__
  return nv_idbfs_em_flight();
#else
  return 0;
#endif
}

int data_sync_em_indent(void) {
#ifdef __EMSCRIPTEN__
  return EM_ASM_INT({ return Module.nvSyncFailuresAttempt && Module.nvSyncCanEm && Date.now() < Module.nvSyncCanEm; });
#else
  return 0;
#endif
}

void data_sync(void) {
#ifdef __EMSCRIPTEN__
  double now, wait_ms, cost;
  int result, kind;
  if (!idbfsBuilt) return;
  while ((result = nv_idbfs_result()) != 0) {
    // Callback finished: success and failure only enter the telemetry now. In
    // case of failure, rearm the class that was in flight.
    int kindResult = EM_ASM_INT({ return Module.nvSyncKindResult || 0; });
    data_sync_apply_result(result, kindResult);
  }
  if (!dirty && !dirtyLight) return;
  now = emscripten_get_now();
  wait_ms = dirty ? NV_DESC_MIN_MS : NV_DESC_LIGHT_MS;
  if (now - lastDesc < wait_ms) return;
  if (nv_idbfs_em_flight()) return;
  if (!nv_idbfs_can_write()) return;
  // Clearing BEFORE calling, and not after, is what guarantees that no write
  // is lost: whoever writes during the walk either has already got into it (and the flag
  // goes back to 1 for an extra, harmless flush) or is blocked on the lock
  // and will be caught on the next one. The costly one would be the opposite — clearing after would erase the
  // mark of a write that the walk did not see.
  kind = dirty ? 1 : 2;
  dirty = 0; dirtyLight = 0;
  lastDesc = now;
  // The lock covers the SYNCHRONOUS part of syncfs, which is where the tree is read.
  NV_FS_LOCK();
  nv_idbfs_write(kind);
  NV_FS_FREE();
  cost = emscripten_get_now() - now;
  data_desc_n++;
  if (cost > data_desc_ms) data_desc_ms = cost;
#endif
}

char *data_path(char *dst, unsigned size, const char *name_str) {
  if (!dir[0] || !name_str || !*name_str) return NULL;
  snprintf(dst, size, "%s/%s", dir, name_str);
  return dst;
}

// A WRITE THAT DOES NOT DESERVE A FLUSH JUST FOR ITSELF.
//
// `leve` chooses between the two clocks at the top of this file: 700 ms for user
// data, 15 s for re-obtainable content. The difference shows up on the Samsung TV
// and not on the LG, because on WASM the flush is FS.syncfs and it costs 30 to 52 ms
// SYNCHRONOUS — measured on the device of #21's reporter, one flush per reporting
// window while he was only moving the focus.
//
// The home's position was the trigger: it is written when the focus rests, and it went
// through the 700 ms path. Walking through the home became one flush per movement.
// A cursor position is re-obtainable — losing it when closing the app costs one scroll,
// against 30-52 ms of stalled frame at every step.
static int writeInner(const char *name_str, const char *content, int light) {
  char path_str[600], tmp[600];
  FILE *f;
  size_t n;
  if (!data_path(path_str, sizeof path_str, name_str)) return 0;
  snprintf(tmp, sizeof tmp, "%s.tmp", path_str);
  NV_FS_LOCK();
  f = fopen(tmp, "w");
  if (!f) { NV_FS_FREE(); return 0; }
  n = content ? strlen(content) : 0;
  if (n && fwrite(content, 1, n, f) != n) { fclose(f); remove(tmp); NV_FS_FREE(); return 0; }
  if (fclose(f) != 0) { remove(tmp); NV_FS_FREE(); return 0; }
  if (rename(tmp, path_str) != 0) { remove(tmp); NV_FS_FREE(); return 0; }
  NV_FS_FREE();
#ifdef __EMSCRIPTEN__
  if (light) dirtyLight = 1; else dirty = 1;
#else
  (void)light;
#endif
  return 1;
}

int data_write(const char *name_str, const char *content) {
  return writeInner(name_str, content, 0);
}

int data_write_light(const char *name_str, const char *content) {
  return writeInner(name_str, content, 1);
}

char *data_read(const char *name_str) {
  char path_str[600];
  FILE *f;
  long n;
  char *buf;
  if (!data_path(path_str, sizeof path_str, name_str)) return NULL;
  NV_FS_LOCK();
  f = fopen(path_str, "rb");
  if (!f) { NV_FS_FREE(); return NULL; }
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n < 0) { fclose(f); NV_FS_FREE(); return NULL; }
  buf = (char *)malloc((size_t)n + 1);
  if (!buf) { fclose(f); NV_FS_FREE(); return NULL; }
  n = (long)fread(buf, 1, (size_t)n, f);
  fclose(f);
  NV_FS_FREE();
  buf[n] = 0;
  return buf;
}

int data_erase(const char *name_str) {
  char path_str[600];
  if (!data_path(path_str, sizeof path_str, name_str)) return 0;
  NV_FS_LOCK();
  if (remove(path_str) != 0) { NV_FS_FREE(); return 0; }
  NV_FS_FREE();
#ifdef __EMSCRIPTEN__
  dirty = 1;
#endif
  return 1;
}

void data_uuid(char *dst, unsigned size) {
  static const char *hex = "0123456789abcdef";
  static int seeded;
  int i;
  if (size < 37) { if (size) dst[0] = 0; return; }
  if (!seeded) {
    srand((unsigned)time(NULL) ^ (unsigned)getpid() ^ (unsigned)(size_t)dst);
    seeded = 1;
  }
  for (i = 0; i < 36; i++) {
    if (i == 8 || i == 13 || i == 18 || i == 23) { dst[i] = '-'; continue; }
    if (i == 14) { dst[i] = '4'; continue; }              // versao
    if (i == 19) { dst[i] = hex[8 + (rand() & 3)]; continue; }  // variante
    dst[i] = hex[rand() & 15];
  }
  dst[36] = 0;
}

const char *data_client_id(void) {
  char *was_read;
  if (clientId[0]) return clientId;

  was_read = data_read("cliente.txt");
  if (was_read) {
    char *end_pos = was_read + strlen(was_read);
    while (end_pos > was_read && (end_pos[-1] == '\n' || end_pos[-1] == '\r' || end_pos[-1] == ' ')) *--end_pos = 0;
    if (was_read[0]) snprintf(clientId, sizeof clientId, "%s", was_read);
    free(was_read);
    if (clientId[0]) return clientId;
  }

  // UUID v4 format because it is what the server receives from Android and the web; the
  // randomness does not need to be cryptographic — this number identifies a
  // device so it does not echo its own write, it protects nothing.
  data_uuid(clientId, sizeof clientId);

  { char line[64];
    snprintf(line, sizeof line, "%s\n", clientId);
    data_write("cliente.txt", line); }
  return clientId;
}

int data_farewell_read(void) {
#ifdef __EMSCRIPTEN__
  // Reads and erases in the same call: the goodbye holds for ONE session, the previous one.
  // This one, if it crashes, must find the key empty.
  int r = EM_ASM_INT({
    try {
      var v = localStorage.getItem("nv-despedida") || "";
      localStorage.removeItem("nv-despedida");
      return v === "fim" ? 1 : v === "oculto" ? 2 : 0;
    } catch (e) { return 0; }
  });
  nv_farewell_arm();
  return r;
#else
  return 0;
#endif
}

void data_farewell_end(void) {
#ifdef __EMSCRIPTEN__
  EM_ASM({ try { localStorage.setItem("nv-despedida", "fim"); } catch (e) {} });
#endif
}

void data_unload_e_quit(void) {
#ifdef __EMSCRIPTEN__
  if (idbfsBuilt) { nv_idbfs_unload_e_quit((int *)&fsBusy); return; }
  EM_ASM({
    try { if (Module.nvQuit) Module.nvQuit(); else tizen.application.getCurrentApplication().exit(); } catch (e) {}
  });
#endif
}

int data_persistent(void) {
#ifdef __EMSCRIPTEN__
  return idbfsBuilt;
#else
  return dir[0] != 0;
#endif
}
