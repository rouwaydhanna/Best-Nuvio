#define _GNU_SOURCE 1
#include "crash.h"
#include "data.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "lang.h"
#include "notices.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif
#if !defined(__EMSCRIPTEN__) && !defined(__APPLE__)
#define NV_CRASH_POSIX 1
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <ucontext.h>
#include <sys/syscall.h>
#include <sys/prctl.h>
#include <elf.h>
#endif

#define CRASH_FILE "falha.txt"
#define CRASH_LINES 44

static int   is_open_f;
static char  lines[CRASH_LINES][200];
static int   nLines;

#ifdef NV_CRASH_POSIX
// ------------------------------------------------------------ the handler
static char path_str[512];
static char maps[4096];
static char stackAlt[65536];

static void esc(int fd, const char *s) { if (s) (void)!write(fd, s, strlen(s)); }
static void escHex(int fd, unsigned long v) {
  char b[24]; int i = 23; b[i] = 0;
  if (!v) b[--i] = '0';
  while (v && i > 2) { int d = (int)(v & 15); b[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v >>= 4; }
  b[--i] = 'x'; b[--i] = '0';
  esc(fd, b + i);
}
static void escDec(int fd, long v) {
  char b[24]; int i = 23, neg = v < 0; b[i] = 0;
  unsigned long u = neg ? (unsigned long)(-v) : (unsigned long)v;
  if (!u) b[--i] = '0';
  while (u && i > 1) { b[--i] = (char)('0' + u % 10); u /= 10; }
  if (neg) b[--i] = '-';
  esc(fd, b + i);
}
static unsigned long hexOf(const char **pp) {
  unsigned long v = 0; const char *p = *pp;
  for (;; p++) {
    int c = *p, d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else break;
    v = v * 16 + (unsigned long)d;
  }
  *pp = p; return v;
}
// Executable mappings parsed from /proc/self/maps (read inside the handler:
// open/read are async-signal-safe, and libs dlopen'ed later are included).
typedef struct { unsigned long ini, end_pos, off; const char *name_str; int nameLen; } Map;
#define CRASH_MAPS 320
static Map ms[CRASH_MAPS]; static int nMs;
static unsigned long spTarget, stackEnd;   // end of the mapping holding sp
static char names[24576]; static int nNames;   // mapping paths, copied
static void mapLine(const char *p, const char *nl) {
  const char *q = p, *name_str;
  Map m;
  m.ini = hexOf(&q); if (*q == '-') q++;
  m.end_pos = hexOf(&q); while (*q == ' ') q++;
  if (spTarget >= m.ini && spTarget < m.end_pos) stackEnd = m.end_pos;
  if (q + 4 > nl || q[2] != 'x' || nMs >= CRASH_MAPS) return;
  q += 4; while (*q == ' ') q++;
  m.off = hexOf(&q);
  name_str = nl; while (name_str > q && name_str[-1] != ' ') name_str--;
  m.nameLen = (int)(nl - name_str);
  if (m.nameLen <= 0 || nNames + m.nameLen > (int)sizeof names) return;
  memcpy(names + nNames, name_str, (size_t)m.nameLen);
  m.name_str = names + nNames; nNames += m.nameLen;
  ms[nMs++] = m;
}
// Streams the file in chunks: a big process (sanitizers, many GL libs) has
// far more than one buffer of mappings.
static void readMaps(void) {
  int fd = open("/proc/self/maps", O_RDONLY), n = 0, r;
  nMs = 0; nNames = 0;
  if (fd < 0) return;
  while ((r = (int)read(fd, maps + n, sizeof maps - 1 - n)) > 0) {
    char *p = maps, *endBuf = maps + n + r, *nl;
    while ((nl = memchr(p, '\n', (size_t)(endBuf - p))) != NULL) { mapLine(p, nl); p = nl + 1; }
    n = (int)(endBuf - p);
    if (n >= (int)sizeof maps - 1) n = 0;   // absurd line: drop it
    memmove(maps, p, (size_t)n);
  }
  close(fd);
}
static const Map *mapOf(unsigned long a) {
  int i;
  for (i = 0; i < nMs; i++) if (a >= ms[i].ini && a < ms[i].end_pos) return &ms[i];
  return NULL;
}
// "<tag> <file offset> <mapping path>" — symbolized on the next launch.
static void escEnd(int fd, const char *tag, unsigned long a) {
  const Map *m = mapOf(a);
  esc(fd, tag); esc(fd, " ");
  if (!m) { esc(fd, "? "); escHex(fd, a); esc(fd, "\n"); return; }
  escHex(fd, a - m->ini + m->off); esc(fd, " ");
  (void)!write(fd, m->name_str, (size_t)m->nameLen); esc(fd, "\n");
}
static void toFail(int sig, siginfo_t *si, void *ucv) {
  int fd = open(path_str, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0) {
    unsigned long pc = 0, lr = 0, sp = 0;
    char thread[20] = "";
    ucontext_t *uc = (ucontext_t *)ucv;
#if defined(__arm__)
    pc = uc->uc_mcontext.arm_pc; lr = uc->uc_mcontext.arm_lr; sp = uc->uc_mcontext.arm_sp;
#elif defined(__x86_64__)
    pc = (unsigned long)uc->uc_mcontext.gregs[REG_RIP]; sp = (unsigned long)uc->uc_mcontext.gregs[REG_RSP];
    lr = *(unsigned long *)sp;
#else
    (void)uc;
#endif
    prctl(PR_GET_NAME, thread, 0, 0, 0);
    spTarget = sp; stackEnd = 0;
    readMaps();
    esc(fd, "versao " NV_VERSION "\n");
    esc(fd, "sinal "); escDec(fd, sig);
    esc(fd, " codigo "); escDec(fd, si ? si->si_code : 0);
    esc(fd, " endereco "); escHex(fd, si ? (unsigned long)si->si_addr : 0);
    esc(fd, " fio "); escDec(fd, (long)syscall(SYS_gettid));
    esc(fd, " "); esc(fd, thread[0] ? thread : "?"); esc(fd, "\n");
    escEnd(fd, "pc", pc);
    escEnd(fd, "lr", lr);
    // Code addresses on the stack, nearest first: return addresses and stale
    // ones mixed (no unwind tables on the ARM build), filtered by the next
    // launch to those that land inside a function.
    // stackEnd bounds the scan so it never reads past the thread's stack.
    if (sp && stackEnd > sp) {
      unsigned long *w = (unsigned long *)sp;
      unsigned long nPal = (stackEnd - sp) / sizeof(unsigned long);
      unsigned long i;
      int found = 0;
      if (nPal > 4096) nPal = 4096;
      for (i = 0; i < nPal && found < 28; i++)
        if (mapOf(w[i])) { escEnd(fd, "st", w[i]); found++; }
    }
    close(fd);
  }
  signal(sig, SIG_DFL);
  raise(sig);
}
// SIGTERM = the system closing us. Roro's "crashes" left no report at all
// (1.5.96: "it just takes me back to LG home screen"), which means no crash
// signal: webOS terminated the app. This records WHO sent it (pid and process
// name), whether the app was on screen, and the memory at that moment, then
// hands over to main.c's own SIGTERM handler.
#define CRASH_TERM_FILE "falha-term.txt"
static char pathTerm[512];
static struct sigaction termPrev;
static volatile int visible = 1;
static void escFile(int fd, const char *path, int max) {
  char b[512]; int f = open(path, O_RDONLY), n;
  if (f < 0) { esc(fd, "?"); return; }
  n = (int)read(f, b, (size_t)(max < (int)sizeof b ? max : (int)sizeof b));
  close(f);
  if (n > 0) { int i; for (i = 0; i < n; i++) if (b[i] == '\n') b[i] = ' '; (void)!write(fd, b, (size_t)n); }
}
static void toFinish(int sig, siginfo_t *si, void *uc) {
  int fd = open(pathTerm, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0) {
    char proc[48] = "/proc/";
    long pid = si ? (long)si->si_pid : 0;
    { char d[24]; int i = 23; long v = pid; d[i] = 0; if (!v) d[--i] = '0';
      while (v && i > 0) { d[--i] = (char)('0' + v % 10); v /= 10; }
      strcat(proc, d + i); strcat(proc, "/comm"); }
    esc(fd, "versao " NV_VERSION "\n");
    esc(fd, "sinal "); escDec(fd, sig);
    esc(fd, " from pid "); escDec(fd, pid); esc(fd, " ("); escFile(fd, proc, 40); esc(fd, ")");
    esc(fd, " uid "); escDec(fd, si ? (long)si->si_uid : -1);
    esc(fd, visible ? " app on screen\n" : " app in background\n");
    esc(fd, "statm "); escFile(fd, "/proc/self/statm", 80); esc(fd, "\n");
    esc(fd, "meminfo "); escFile(fd, "/proc/meminfo", 160); esc(fd, "\n");
    close(fd);
  }
  if ((termPrev.sa_flags & SA_SIGINFO) && termPrev.sa_sigaction)
    termPrev.sa_sigaction(sig, si, uc);
  else if (termPrev.sa_handler != SIG_DFL && termPrev.sa_handler != SIG_IGN && termPrev.sa_handler)
    termPrev.sa_handler(sig);
  else { signal(sig, SIG_DFL); raise(sig); }
}
void crash_visible(int v) { visible = v != 0; }
void crash_install(void) {
  struct sigaction sa;
  stack_t st;
  static const int SIGNALS[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
  unsigned i;
  data_path(path_str, sizeof path_str, CRASH_FILE);
  if (!path_str[0]) return;
  st.ss_sp = stackAlt; st.ss_size = sizeof stackAlt; st.ss_flags = 0;
  sigaltstack(&st, NULL);
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = toFail;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
  sigemptyset(&sa.sa_mask);
  for (i = 0; i < sizeof SIGNALS / sizeof SIGNALS[0]; i++) sigaction(SIGNALS[i], &sa, NULL);
  // SIGTERM: after main.c installed its own (kept and called).
  data_path(pathTerm, sizeof pathTerm, CRASH_TERM_FILE);
  if (pathTerm[0]) {
    struct sigaction st2;
    memset(&st2, 0, sizeof st2);
    st2.sa_sigaction = toFinish;
    st2.sa_flags = SA_SIGINFO;
    sigemptyset(&st2.sa_mask);
    sigaction(SIGTERM, &st2, &termPrev);
  }
}

// ------------------------------------------------------- next launch
// Function containing `off` (a FILE offset) in the ELF at `path`: program
// headers turn it into a vaddr, then .symtab (or .dynsym) gives the name.
static int symbol(const char *path, unsigned long off, char *dst, size_t n) {
  FILE *f = fopen(path, "rb");
  unsigned char id[EI_NIDENT];
  int ok = 0;
  dst[0] = 0;
  if (!f) return 0;
  if (fread(id, 1, EI_NIDENT, f) != EI_NIDENT || memcmp(id, ELFMAG, SELFMAG)) { fclose(f); return 0; }
#define SIMB_ELF(Ehdr, Phdr, Shdr, Sym, ST_TYPE)                                          \
  {                                                                                       \
    Ehdr eh; Phdr ph; Shdr sh, shStr; Sym sy;                                             \
    unsigned long va = 0, best = 0; int i, found = 0, hasSym = 0;                       \
    char name_str[160] = "";                                                                  \
    rewind(f); if (fread(&eh, sizeof eh, 1, f) != 1) goto end_pos;                            \
    for (i = 0; i < eh.e_phnum; i++) {                                                    \
      fseek(f, (long)(eh.e_phoff + (unsigned long)i * eh.e_phentsize), SEEK_SET);         \
      if (fread(&ph, sizeof ph, 1, f) != 1) goto end_pos;                                     \
      if (ph.p_type == PT_LOAD && off >= ph.p_offset && off < ph.p_offset + ph.p_filesz) { \
        va = off - ph.p_offset + ph.p_vaddr; found = 1; break; }                          \
    }                                                                                     \
    if (!found) goto end_pos;                                                                 \
    for (int pass = 0; pass < 2 && !hasSym; pass++)                                       \
    for (i = 0; i < eh.e_shnum; i++) {                                                    \
      unsigned long k, nsy;                                                               \
      fseek(f, (long)(eh.e_shoff + (unsigned long)i * eh.e_shentsize), SEEK_SET);         \
      if (fread(&sh, sizeof sh, 1, f) != 1) goto end_pos;                                     \
      if (sh.sh_type != (pass == 0 ? SHT_SYMTAB : SHT_DYNSYM)) continue;                  \
      hasSym = 1;                                                                         \
      fseek(f, (long)(eh.e_shoff + (unsigned long)sh.sh_link * eh.e_shentsize), SEEK_SET); \
      if (fread(&shStr, sizeof shStr, 1, f) != 1) goto end_pos;                               \
      nsy = sh.sh_entsize ? sh.sh_size / sh.sh_entsize : 0;                               \
      for (k = 0; k < nsy; k++) {                                                         \
        unsigned long v;                                                                  \
        fseek(f, (long)(sh.sh_offset + k * sh.sh_entsize), SEEK_SET);                     \
        if (fread(&sy, sizeof sy, 1, f) != 1) break;                                      \
        if (ST_TYPE(sy.st_info) != STT_FUNC || !sy.st_value) continue;                    \
        v = sy.st_value & ~1UL;   /* Thumb bit */                                         \
        if (va >= v && va < v + (sy.st_size ? sy.st_size : 1) && v >= best) {           \
          long at = ftell(f);                                                             \
          best = v;                                                                     \
          fseek(f, (long)(shStr.sh_offset + sy.st_name), SEEK_SET);                       \
          if (!fgets(name_str, sizeof name_str, f)) name_str[0] = 0;                                  \
          fseek(f, at, SEEK_SET);                                                         \
        }                                                                                 \
      }                                                                                   \
    }                                                                                     \
    if (name_str[0]) { snprintf(dst, n, "%s+0x%lx", name_str, va - best); ok = 1; }             \
    else snprintf(dst, n, "va 0x%lx", va);                                                \
  }
  if (id[EI_CLASS] == ELFCLASS32) SIMB_ELF(Elf32_Ehdr, Elf32_Phdr, Elf32_Shdr, Elf32_Sym, ELF32_ST_TYPE)
  else SIMB_ELF(Elf64_Ehdr, Elf64_Phdr, Elf64_Shdr, Elf64_Sym, ELF64_ST_TYPE)
end_pos:
  fclose(f);
  return ok;
}
#else
void crash_install(void) {}
void crash_visible(int v) { (void)v; }
#endif

static void line(const char *s) {
  if (nLines < CRASH_LINES) snprintf(lines[nLines++], sizeof lines[0], "%s", s);
}

void crash_start(int died) {
  char *rel = data_read(CRASH_FILE);
  if (!died && !rel) return;
  nLines = 0;
  if (rel) {
    char *p = rel, *nl;
    int stack = 0;
    line("Crash report (signal) from the previous session:");
    while (*p) {
      char l[600], out[220];
      nl = strchr(p, '\n');
      snprintf(l, sizeof l, "%.*s", nl ? (int)(nl - p) : (int)strlen(p), p);
      p = nl ? nl + 1 : p + strlen(p);
#ifdef NV_CRASH_POSIX
      { char tag[8], path[400], sym[200]; unsigned long off;
        if (sscanf(l, "%7s %lx %399s", tag, &off, path) == 3 &&
            (!strcmp(tag, "pc") || !strcmp(tag, "lr") || !strcmp(tag, "st"))) {
          const char *base = strrchr(path, '/');
          int good = symbol(path, off, sym, sizeof sym);
          if (!strcmp(tag, "st")) { if (!good || stack >= 18) continue; stack++; }
          snprintf(out, sizeof out, "%s %s  (%s 0x%lx)", tag, sym[0] ? sym : "?", base ? base + 1 : path, off);
          line(out);
          continue;
        } }
#endif
      line(l);
    }
    free(rel);
    data_erase(CRASH_FILE);
  } else {
    // No crash signal: webOS closed the app (SIGTERM, recorded with its sender
    // in falha-term.txt), killed it outright (SIGKILL, nothing recorded), or
    // the TV went off. Worth a card when the video stack was busy at the end
    // and the app was on screen.
    char *term = data_read(CRASH_TERM_FILE);
    FILE *f = fopen("/tmp/nuvio-anterior.log", "rb");
    int video = 0, inScreen = !term || strstr(term, "app on screen") != NULL;
    // 64 KB: frame telemetry (~500 bytes every 3 s) kept writing while the
    // app sat in the background, and an 8 KB tail had already lost the
    // trailer lines by the time the system closed it.
    static char tail[65536];
    tail[0] = 0;
    if (f) {
      long size; size_t n;
      fseek(f, 0, SEEK_END); size = ftell(f);
      fseek(f, size > (long)sizeof tail - 1 ? size - (long)sizeof tail + 1 : 0, SEEK_SET);
      n = fread(tail, 1, sizeof tail - 1, f); tail[n] = 0;
      fclose(f);
      video = strstr(tail, "[trailer]") || strstr(tail, "[video]");
    }
    if (term) printf("[crash] SIGTERM from the previous session: %s\n", term);
    // On screen or not: Roro's exits left no card in 1.5.102 either, which
    // fits the system first hiding the app and closing it in the background.
    (void)inScreen;
    if (!video) {
      printf("[crash] previous session without farewell (%s, %s): no card\n",
             term ? "SIGTERM" : "no signal", inScreen ? "on screen" : "in the background");
      if (term) { free(term); data_erase(CRASH_TERM_FILE); }
      return;
    }
    if (term) {
      char *p = term, *nl;
      line(inScreen ? "The system closed the app (SIGTERM) while it was on screen:"
                   : "The system closed the app (SIGTERM) after it went to the background:");
      while (*p) {
        char l[600], out[200];
        nl = strchr(p, '\n');
        snprintf(l, sizeof l, "%.*s", nl ? (int)(nl - p) : (int)strlen(p), p);
        p = nl ? nl + 1 : p + strlen(p);
        if (!strncmp(l, "meminfo ", 8)) {
          long tot = 0, liv = 0, avail = 0; const char *q;
          if ((q = strstr(l, "MemTotal:"))) tot = atol(q + 9);
          if ((q = strstr(l, "MemFree:"))) liv = atol(q + 8);
          if ((q = strstr(l, "MemAvailable:"))) avail = atol(q + 13);
          snprintf(out, sizeof out, "TV memory: total %ld MB, free %ld MB, available %ld MB",
                   tot / 1024, liv / 1024, avail / 1024);
          line(out);
        } else if (!strncmp(l, "statm ", 6)) {
          long pg = 0, res = 0;
          sscanf(l + 6, "%ld %ld", &pg, &res);
          snprintf(out, sizeof out, "App memory (RSS): %ld MB", res * 4096 / 1048576);
          line(out);
        } else line(l);
      }
      free(term); data_erase(CRASH_TERM_FILE);
    } else {
      line("The app was killed without any signal (SIGKILL: usually the system");
      line("out of memory), or the TV was switched off.");
    }
    // Memory just before: the last frame telemetry line.
    { char *q = NULL, *r = tail;
      while ((r = strstr(r, "FPS="))) { q = r; r += 4; }
      if (q && (r = strstr(q, "rss="))) {
        char out[120]; int n = 0;
        while (r[n] && r[n] != '\n' && n < 100) n++;
        snprintf(out, sizeof out, "Last telemetry: %.*s", n, r);
        line(out);
      } }
  }
  // The last lines the previous session wrote.
  { FILE *f = fopen("/tmp/nuvio-anterior.log", "rb");
    if (f) {
      static char buf[65536];
      long size, of; size_t n; char *p, *ini[18]; int k = 0, i;
      fseek(f, 0, SEEK_END); size = ftell(f);
      of = size > (long)sizeof buf - 1 ? size - (long)sizeof buf + 1 : 0;
      fseek(f, of, SEEK_SET);
      n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0;
      fclose(f);
      for (p = buf + n; p > buf && k < 18; ) {
        char *q = p - 1;
        if (*q == '\n') { *q = 0; p = q; continue; }
        while (q > buf && q[-1] != '\n') q--;
        // Frame telemetry every 3 s would crowd out the lines that matter:
        // the last 4 lines, then only the trailer/video/window/key lines.
        { static const char *const TAGS[] = { "[trailer]", "[video] plano", "[video] load", "[video] acb",
            "[video] volume", "[janela]", "[main]", "[mem]", "[tecla]", "[video] tv", "[fakeacb]" };
          int worth = 0, t;
          if (strncmp(q, "FPS=", 4) && strncmp(q, "[quadro]", 8) && strncmp(q, "[falha]", 7)) {
            if (k < 4) worth = 1;
            for (t = 0; !worth && t < (int)(sizeof TAGS / sizeof *TAGS); t++)
              if (!strncmp(q, TAGS[t], strlen(TAGS[t]))) worth = 1;
          }
          if (worth) ini[k++] = q; }
        p = q;
      }
      line("");
      line("Last log lines:");
      for (i = k - 1; i >= 0; i--) line(ini[i]);
    } }
  is_open_f = 1;
  printf("[crash] report from the previous session on screen (%d lines)\n", nLines);
  for (int i = 0; i < nLines; i++) printf("[crash] %s\n", lines[i]);
  fflush(stdout);
}

int crash_is_open(void) { return is_open_f; }
int crash_event(const SDL_Event *e) {
  if (!is_open_f) return 0;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    // OK uploads the whole log (dpaste.com, notices.c) and the link shows
    // at the bottom; Back closes.
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) notices_send_log_current();
    else if (k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
        k == SDLK_BACKSPACE || e->key.keysym.scancode == NV_SCANCODE_BACK) is_open_f = 0;
  }
  return 1;
}
void crash_draw(Uint32 now) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float y = 56.0f;
  int i;
  (void)now;
  if (!is_open_f) return;
  gfx_color(screen, 0.0f, 0.04f, 0.04f, 0.05f, 0.97f);
  { TxtLine t = txt_line(TXT_BODY, i18n("Roroflix closed unexpectedly last time. Please take a photo of this screen."),
                           255, 210, 120, 255);
    txt_draw_alpha(t, 64.0f, y, 1.0f); y += t.h + 18.0f; }
  for (i = 0; i < nLines && y < NV_SCREEN_H - 80.0f; i++) {
    TxtLine t = txt_line_cut(TXT_CAPTION2, lines[i][0] ? lines[i] : " ", 235, 235, 235, 255,
                                 NV_SCREEN_W - 128.0f);
    txt_draw_alpha(t, 64.0f, y, 1.0f);
    y += t.h + 4.0f;
  }
  { static char b[200];
    int st = notices_send_state();
    const char *txt;
    if (st == 1) txt = i18n("Sending the log…");
    else if (st == 2 && notices_send_link()[0]) {
      snprintf(b, sizeof b, i18n("Log sent: %s  (send this link) · Back closes"), notices_send_link());
      txt = b;
    } else if (st == 3) txt = i18n("Could not send the log. OK tries again · Back closes");
    else txt = i18n("OK uploads the full log and shows a link · Back closes");
    { TxtLine t = txt_line(TXT_BODY, txt, st == 2 ? 140 : 200, st == 2 ? 220 : 200, st == 2 ? 160 : 200, 255);
      txt_draw_alpha(t, 64.0f, NV_SCREEN_H - 64.0f, 1.0f); } }
}
