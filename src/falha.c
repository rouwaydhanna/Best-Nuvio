#define _GNU_SOURCE 1
#include "falha.h"
#include "dados.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "idioma.h"
#include "avisos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#if !defined(__EMSCRIPTEN__) && !defined(__APPLE__)
#define NV_FALHA_POSIX 1
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <ucontext.h>
#include <sys/syscall.h>
#include <sys/prctl.h>
#include <elf.h>
#endif

#define FALHA_ARQ "falha.txt"
#define FALHA_LINHAS 44

static int   aberta;
static char  linhas[FALHA_LINHAS][200];
static int   nLinhas;

#ifdef NV_FALHA_POSIX
// ------------------------------------------------------------ the handler
static char caminho[512];
static char mapas[4096];
static char pilhaAlt[65536];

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
static unsigned long hexDe(const char **pp) {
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
typedef struct { unsigned long ini, fim, off; const char *nome; int nomeLen; } Mapa;
#define FALHA_MAPAS 320
static Mapa ms[FALHA_MAPAS]; static int nMs;
static unsigned long spAlvo, pilhaFim;   // end of the mapping holding sp
static char nomes[24576]; static int nNomes;   // mapping paths, copied
static void mapaLinha(const char *p, const char *nl) {
  const char *q = p, *nome;
  Mapa m;
  m.ini = hexDe(&q); if (*q == '-') q++;
  m.fim = hexDe(&q); while (*q == ' ') q++;
  if (spAlvo >= m.ini && spAlvo < m.fim) pilhaFim = m.fim;
  if (q + 4 > nl || q[2] != 'x' || nMs >= FALHA_MAPAS) return;
  q += 4; while (*q == ' ') q++;
  m.off = hexDe(&q);
  nome = nl; while (nome > q && nome[-1] != ' ') nome--;
  m.nomeLen = (int)(nl - nome);
  if (m.nomeLen <= 0 || nNomes + m.nomeLen > (int)sizeof nomes) return;
  memcpy(nomes + nNomes, nome, (size_t)m.nomeLen);
  m.nome = nomes + nNomes; nNomes += m.nomeLen;
  ms[nMs++] = m;
}
// Streams the file in chunks: a big process (sanitizers, many GL libs) has
// far more than one buffer of mappings.
static void lerMapas(void) {
  int fd = open("/proc/self/maps", O_RDONLY), n = 0, r;
  nMs = 0; nNomes = 0;
  if (fd < 0) return;
  while ((r = (int)read(fd, mapas + n, sizeof mapas - 1 - n)) > 0) {
    char *p = mapas, *fimBuf = mapas + n + r, *nl;
    while ((nl = memchr(p, '\n', (size_t)(fimBuf - p))) != NULL) { mapaLinha(p, nl); p = nl + 1; }
    n = (int)(fimBuf - p);
    if (n >= (int)sizeof mapas - 1) n = 0;   // absurd line: drop it
    memmove(mapas, p, (size_t)n);
  }
  close(fd);
}
static const Mapa *mapaDe(unsigned long a) {
  int i;
  for (i = 0; i < nMs; i++) if (a >= ms[i].ini && a < ms[i].fim) return &ms[i];
  return NULL;
}
// "<tag> <file offset> <mapping path>" — symbolized on the next launch.
static void escEnd(int fd, const char *tag, unsigned long a) {
  const Mapa *m = mapaDe(a);
  esc(fd, tag); esc(fd, " ");
  if (!m) { esc(fd, "? "); escHex(fd, a); esc(fd, "\n"); return; }
  escHex(fd, a - m->ini + m->off); esc(fd, " ");
  (void)!write(fd, m->nome, (size_t)m->nomeLen); esc(fd, "\n");
}
static void aoFalhar(int sig, siginfo_t *si, void *ucv) {
  int fd = open(caminho, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0) {
    unsigned long pc = 0, lr = 0, sp = 0;
    char fio[20] = "";
    ucontext_t *uc = (ucontext_t *)ucv;
#if defined(__arm__)
    pc = uc->uc_mcontext.arm_pc; lr = uc->uc_mcontext.arm_lr; sp = uc->uc_mcontext.arm_sp;
#elif defined(__x86_64__)
    pc = (unsigned long)uc->uc_mcontext.gregs[REG_RIP]; sp = (unsigned long)uc->uc_mcontext.gregs[REG_RSP];
    lr = *(unsigned long *)sp;
#else
    (void)uc;
#endif
    prctl(PR_GET_NAME, fio, 0, 0, 0);
    spAlvo = sp; pilhaFim = 0;
    lerMapas();
    esc(fd, "versao " NV_VERSAO "\n");
    esc(fd, "sinal "); escDec(fd, sig);
    esc(fd, " codigo "); escDec(fd, si ? si->si_code : 0);
    esc(fd, " endereco "); escHex(fd, si ? (unsigned long)si->si_addr : 0);
    esc(fd, " fio "); escDec(fd, (long)syscall(SYS_gettid));
    esc(fd, " "); esc(fd, fio[0] ? fio : "?"); esc(fd, "\n");
    escEnd(fd, "pc", pc);
    escEnd(fd, "lr", lr);
    // Code addresses on the stack, nearest first: return addresses and stale
    // ones mixed (no unwind tables on the ARM build), filtered by the next
    // launch to those that land inside a function.
    // pilhaFim bounds the scan so it never reads past the thread's stack.
    if (sp && pilhaFim > sp) {
      unsigned long *w = (unsigned long *)sp;
      unsigned long nPal = (pilhaFim - sp) / sizeof(unsigned long);
      unsigned long i;
      int achados = 0;
      if (nPal > 4096) nPal = 4096;
      for (i = 0; i < nPal && achados < 28; i++)
        if (mapaDe(w[i])) { escEnd(fd, "st", w[i]); achados++; }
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
#define FALHA_TERM_ARQ "falha-term.txt"
static char caminhoTerm[512];
static struct sigaction termAnterior;
static volatile int visivel = 1;
static void escArq(int fd, const char *path, int max) {
  char b[512]; int f = open(path, O_RDONLY), n;
  if (f < 0) { esc(fd, "?"); return; }
  n = (int)read(f, b, (size_t)(max < (int)sizeof b ? max : (int)sizeof b));
  close(f);
  if (n > 0) { int i; for (i = 0; i < n; i++) if (b[i] == '\n') b[i] = ' '; (void)!write(fd, b, (size_t)n); }
}
static void aoTerminar(int sig, siginfo_t *si, void *uc) {
  int fd = open(caminhoTerm, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0) {
    char proc[48] = "/proc/";
    long pid = si ? (long)si->si_pid : 0;
    { char d[24]; int i = 23; long v = pid; d[i] = 0; if (!v) d[--i] = '0';
      while (v && i > 0) { d[--i] = (char)('0' + v % 10); v /= 10; }
      strcat(proc, d + i); strcat(proc, "/comm"); }
    esc(fd, "versao " NV_VERSAO "\n");
    esc(fd, "sinal "); escDec(fd, sig);
    esc(fd, " from pid "); escDec(fd, pid); esc(fd, " ("); escArq(fd, proc, 40); esc(fd, ")");
    esc(fd, " uid "); escDec(fd, si ? (long)si->si_uid : -1);
    esc(fd, visivel ? " app on screen\n" : " app in background\n");
    esc(fd, "statm "); escArq(fd, "/proc/self/statm", 80); esc(fd, "\n");
    esc(fd, "meminfo "); escArq(fd, "/proc/meminfo", 160); esc(fd, "\n");
    close(fd);
  }
  if ((termAnterior.sa_flags & SA_SIGINFO) && termAnterior.sa_sigaction)
    termAnterior.sa_sigaction(sig, si, uc);
  else if (termAnterior.sa_handler != SIG_DFL && termAnterior.sa_handler != SIG_IGN && termAnterior.sa_handler)
    termAnterior.sa_handler(sig);
  else { signal(sig, SIG_DFL); raise(sig); }
}
void falha_visivel(int v) { visivel = v != 0; }
void falha_instalar(void) {
  struct sigaction sa;
  stack_t st;
  static const int SINAIS[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
  unsigned i;
  dados_caminho(caminho, sizeof caminho, FALHA_ARQ);
  if (!caminho[0]) return;
  st.ss_sp = pilhaAlt; st.ss_size = sizeof pilhaAlt; st.ss_flags = 0;
  sigaltstack(&st, NULL);
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = aoFalhar;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
  sigemptyset(&sa.sa_mask);
  for (i = 0; i < sizeof SINAIS / sizeof SINAIS[0]; i++) sigaction(SINAIS[i], &sa, NULL);
  // SIGTERM: after main.c installed its own (kept and called).
  dados_caminho(caminhoTerm, sizeof caminhoTerm, FALHA_TERM_ARQ);
  if (caminhoTerm[0]) {
    struct sigaction st2;
    memset(&st2, 0, sizeof st2);
    st2.sa_sigaction = aoTerminar;
    st2.sa_flags = SA_SIGINFO;
    sigemptyset(&st2.sa_mask);
    sigaction(SIGTERM, &st2, &termAnterior);
  }
}

// ------------------------------------------------------- next launch
// Function containing `off` (a FILE offset) in the ELF at `path`: program
// headers turn it into a vaddr, then .symtab (or .dynsym) gives the name.
static int simbolo(const char *path, unsigned long off, char *dst, size_t n) {
  FILE *f = fopen(path, "rb");
  unsigned char id[EI_NIDENT];
  int ok = 0;
  dst[0] = 0;
  if (!f) return 0;
  if (fread(id, 1, EI_NIDENT, f) != EI_NIDENT || memcmp(id, ELFMAG, SELFMAG)) { fclose(f); return 0; }
#define SIMB_ELF(Ehdr, Phdr, Shdr, Sym, ST_TYPE)                                          \
  {                                                                                       \
    Ehdr eh; Phdr ph; Shdr sh, shStr; Sym sy;                                             \
    unsigned long va = 0, melhor = 0; int i, achou = 0, temSym = 0;                       \
    char nome[160] = "";                                                                  \
    rewind(f); if (fread(&eh, sizeof eh, 1, f) != 1) goto fim;                            \
    for (i = 0; i < eh.e_phnum; i++) {                                                    \
      fseek(f, (long)(eh.e_phoff + (unsigned long)i * eh.e_phentsize), SEEK_SET);         \
      if (fread(&ph, sizeof ph, 1, f) != 1) goto fim;                                     \
      if (ph.p_type == PT_LOAD && off >= ph.p_offset && off < ph.p_offset + ph.p_filesz) { \
        va = off - ph.p_offset + ph.p_vaddr; achou = 1; break; }                          \
    }                                                                                     \
    if (!achou) goto fim;                                                                 \
    for (int pass = 0; pass < 2 && !temSym; pass++)                                       \
    for (i = 0; i < eh.e_shnum; i++) {                                                    \
      unsigned long k, nsy;                                                               \
      fseek(f, (long)(eh.e_shoff + (unsigned long)i * eh.e_shentsize), SEEK_SET);         \
      if (fread(&sh, sizeof sh, 1, f) != 1) goto fim;                                     \
      if (sh.sh_type != (pass == 0 ? SHT_SYMTAB : SHT_DYNSYM)) continue;                  \
      temSym = 1;                                                                         \
      fseek(f, (long)(eh.e_shoff + (unsigned long)sh.sh_link * eh.e_shentsize), SEEK_SET); \
      if (fread(&shStr, sizeof shStr, 1, f) != 1) goto fim;                               \
      nsy = sh.sh_entsize ? sh.sh_size / sh.sh_entsize : 0;                               \
      for (k = 0; k < nsy; k++) {                                                         \
        unsigned long v;                                                                  \
        fseek(f, (long)(sh.sh_offset + k * sh.sh_entsize), SEEK_SET);                     \
        if (fread(&sy, sizeof sy, 1, f) != 1) break;                                      \
        if (ST_TYPE(sy.st_info) != STT_FUNC || !sy.st_value) continue;                    \
        v = sy.st_value & ~1UL;   /* Thumb bit */                                         \
        if (va >= v && va < v + (sy.st_size ? sy.st_size : 1) && v >= melhor) {           \
          long at = ftell(f);                                                             \
          melhor = v;                                                                     \
          fseek(f, (long)(shStr.sh_offset + sy.st_name), SEEK_SET);                       \
          if (!fgets(nome, sizeof nome, f)) nome[0] = 0;                                  \
          fseek(f, at, SEEK_SET);                                                         \
        }                                                                                 \
      }                                                                                   \
    }                                                                                     \
    if (nome[0]) { snprintf(dst, n, "%s+0x%lx", nome, va - melhor); ok = 1; }             \
    else snprintf(dst, n, "va 0x%lx", va);                                                \
  }
  if (id[EI_CLASS] == ELFCLASS32) SIMB_ELF(Elf32_Ehdr, Elf32_Phdr, Elf32_Shdr, Elf32_Sym, ELF32_ST_TYPE)
  else SIMB_ELF(Elf64_Ehdr, Elf64_Phdr, Elf64_Shdr, Elf64_Sym, ELF64_ST_TYPE)
fim:
  fclose(f);
  return ok;
}
#else
void falha_instalar(void) {}
void falha_visivel(int v) { (void)v; }
#endif

static void linha(const char *s) {
  if (nLinhas < FALHA_LINHAS) snprintf(linhas[nLinhas++], sizeof linhas[0], "%s", s);
}

void falha_iniciar(int morreu) {
  char *rel = dados_ler(FALHA_ARQ);
  if (!morreu && !rel) return;
  nLinhas = 0;
  if (rel) {
    char *p = rel, *nl;
    int pilha = 0;
    linha("Crash report (signal) from the previous session:");
    while (*p) {
      char l[600], out[220];
      nl = strchr(p, '\n');
      snprintf(l, sizeof l, "%.*s", nl ? (int)(nl - p) : (int)strlen(p), p);
      p = nl ? nl + 1 : p + strlen(p);
#ifdef NV_FALHA_POSIX
      { char tag[8], path[400], sym[200]; unsigned long off;
        if (sscanf(l, "%7s %lx %399s", tag, &off, path) == 3 &&
            (!strcmp(tag, "pc") || !strcmp(tag, "lr") || !strcmp(tag, "st"))) {
          const char *base = strrchr(path, '/');
          int bom = simbolo(path, off, sym, sizeof sym);
          if (!strcmp(tag, "st")) { if (!bom || pilha >= 18) continue; pilha++; }
          snprintf(out, sizeof out, "%s %s  (%s 0x%lx)", tag, sym[0] ? sym : "?", base ? base + 1 : path, off);
          linha(out);
          continue;
        } }
#endif
      linha(l);
    }
    free(rel);
    dados_apagar(FALHA_ARQ);
  } else {
    // No crash signal: webOS closed the app (SIGTERM, recorded with its sender
    // in falha-term.txt), killed it outright (SIGKILL, nothing recorded), or
    // the TV went off. Worth a card when the video stack was busy at the end
    // and the app was on screen.
    char *term = dados_ler(FALHA_TERM_ARQ);
    FILE *f = fopen("/tmp/nuvio-anterior.log", "rb");
    int video = 0, naTela = !term || strstr(term, "app on screen") != NULL;
    // 64 KB: frame telemetry (~500 bytes every 3 s) kept writing while the
    // app sat in the background, and an 8 KB tail had already lost the
    // trailer lines by the time the system closed it.
    static char cauda[65536];
    cauda[0] = 0;
    if (f) {
      long tam; size_t n;
      fseek(f, 0, SEEK_END); tam = ftell(f);
      fseek(f, tam > (long)sizeof cauda - 1 ? tam - (long)sizeof cauda + 1 : 0, SEEK_SET);
      n = fread(cauda, 1, sizeof cauda - 1, f); cauda[n] = 0;
      fclose(f);
      video = strstr(cauda, "[trailer]") || strstr(cauda, "[video]");
    }
    if (term) printf("[falha] SIGTERM da sessao anterior: %s\n", term);
    // On screen or not: Roro's exits left no card in 1.5.102 either, which
    // fits the system first hiding the app and closing it in the background.
    (void)naTela;
    if (!video) {
      printf("[falha] sessao anterior sem despedida (%s, %s): sem cartao\n",
             term ? "SIGTERM" : "sem sinal", naTela ? "na tela" : "em segundo plano");
      if (term) { free(term); dados_apagar(FALHA_TERM_ARQ); }
      return;
    }
    if (term) {
      char *p = term, *nl;
      linha(naTela ? "The system closed the app (SIGTERM) while it was on screen:"
                   : "The system closed the app (SIGTERM) after it went to the background:");
      while (*p) {
        char l[600], out[200];
        nl = strchr(p, '\n');
        snprintf(l, sizeof l, "%.*s", nl ? (int)(nl - p) : (int)strlen(p), p);
        p = nl ? nl + 1 : p + strlen(p);
        if (!strncmp(l, "meminfo ", 8)) {
          long tot = 0, liv = 0, disp = 0; const char *q;
          if ((q = strstr(l, "MemTotal:"))) tot = atol(q + 9);
          if ((q = strstr(l, "MemFree:"))) liv = atol(q + 8);
          if ((q = strstr(l, "MemAvailable:"))) disp = atol(q + 13);
          snprintf(out, sizeof out, "TV memory: total %ld MB, free %ld MB, available %ld MB",
                   tot / 1024, liv / 1024, disp / 1024);
          linha(out);
        } else if (!strncmp(l, "statm ", 6)) {
          long pg = 0, res = 0;
          sscanf(l + 6, "%ld %ld", &pg, &res);
          snprintf(out, sizeof out, "App memory (RSS): %ld MB", res * 4096 / 1048576);
          linha(out);
        } else linha(l);
      }
      free(term); dados_apagar(FALHA_TERM_ARQ);
    } else {
      linha("The app was killed without any signal (SIGKILL: usually the system");
      linha("out of memory), or the TV was switched off.");
    }
    // Memory just before: the last frame telemetry line.
    { char *q = NULL, *r = cauda;
      while ((r = strstr(r, "FPS="))) { q = r; r += 4; }
      if (q && (r = strstr(q, "rss="))) {
        char out[120]; int n = 0;
        while (r[n] && r[n] != '\n' && n < 100) n++;
        snprintf(out, sizeof out, "Last telemetry: %.*s", n, r);
        linha(out);
      } }
  }
  // The last lines the previous session wrote.
  { FILE *f = fopen("/tmp/nuvio-anterior.log", "rb");
    if (f) {
      static char buf[65536];
      long tam, de; size_t n; char *p, *ini[18]; int k = 0, i;
      fseek(f, 0, SEEK_END); tam = ftell(f);
      de = tam > (long)sizeof buf - 1 ? tam - (long)sizeof buf + 1 : 0;
      fseek(f, de, SEEK_SET);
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
          int vale = 0, t;
          if (strncmp(q, "FPS=", 4) && strncmp(q, "[quadro]", 8) && strncmp(q, "[falha]", 7)) {
            if (k < 4) vale = 1;
            for (t = 0; !vale && t < (int)(sizeof TAGS / sizeof *TAGS); t++)
              if (!strncmp(q, TAGS[t], strlen(TAGS[t]))) vale = 1;
          }
          if (vale) ini[k++] = q; }
        p = q;
      }
      linha("");
      linha("Last log lines:");
      for (i = k - 1; i >= 0; i--) linha(ini[i]);
    } }
  aberta = 1;
  printf("[falha] relatorio da sessao anterior na tela (%d linhas)\n", nLinhas);
  for (int i = 0; i < nLinhas; i++) printf("[falha] %s\n", linhas[i]);
  fflush(stdout);
}

int falha_aberta(void) { return aberta; }
int falha_evento(const SDL_Event *e) {
  if (!aberta) return 0;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    // OK uploads the whole log (dpaste.com, avisos.c) and the link shows
    // at the bottom; Back closes.
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) avisos_enviar_registro_atual();
    else if (k == SDLK_AC_BACK || k == SDLK_ESCAPE ||
        k == SDLK_BACKSPACE || e->key.keysym.scancode == NV_SCANCODE_BACK) aberta = 0;
  }
  return 1;
}
void falha_desenhar(Uint32 agora) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  float y = 56.0f;
  int i;
  (void)agora;
  if (!aberta) return;
  gfx_cor(tela, 0.0f, 0.04f, 0.04f, 0.05f, 0.97f);
  { TxtLinha t = txt_linha(TXT_BODY, i18n("O Nuvio fechou inesperadamente da última vez. Tire uma foto desta tela."),
                           255, 210, 120, 255);
    txt_desenhar_alpha(t, 64.0f, y, 1.0f); y += t.h + 18.0f; }
  for (i = 0; i < nLinhas && y < NV_TELA_H - 80.0f; i++) {
    TxtLinha t = txt_linha_corta(TXT_CAPTION2, linhas[i][0] ? linhas[i] : " ", 235, 235, 235, 255,
                                 NV_TELA_W - 128.0f);
    txt_desenhar_alpha(t, 64.0f, y, 1.0f);
    y += t.h + 4.0f;
  }
  { static char b[200];
    int st = avisos_envio_estado();
    const char *txt;
    if (st == 1) txt = i18n("Enviando o log…");
    else if (st == 2 && avisos_envio_link()[0]) {
      snprintf(b, sizeof b, i18n("Log enviado: %s  (mande este link) · Voltar fecha"), avisos_envio_link());
      txt = b;
    } else if (st == 3) txt = i18n("Não foi possível enviar o log. OK tenta de novo · Voltar fecha");
    else txt = i18n("OK envia o log completo e mostra um link · Voltar fecha");
    { TxtLinha t = txt_linha(TXT_BODY, txt, st == 2 ? 140 : 200, st == 2 ? 220 : 200, st == 2 ? 160 : 200, 255);
      txt_desenhar_alpha(t, 64.0f, NV_TELA_H - 64.0f, 1.0f); } }
}
