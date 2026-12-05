// UPDATE card — "1.0.54 is out, and this is what changed".
//
// WHY IT EXISTS: the app is installed by hand (.ipk via the Homebrew Channel,
// .wgt signed by the user) and there is no store to notify. Whoever installed
// 1.0.50 stays on it until they read GitHub on their own — and the reports of
// an already fixed defect ("still doing the same thing") are partly this.
//
// WHERE IT COMES FROM: the repository's latest release, through GitHub's public
// API (60 queries per hour per IP without a token — one per app opening does not
// come close). `tag_name` gives the version, `body` is the notes in Markdown.
// The notes are shown as text: "##" headings become section lines, "- **x**"
// becomes "• x", the rest of the markup drops. The "## Notes" section (how to
// install) and what comes after it are left out: it is boilerplate on every
// release.
//
// ONCE PER VERSION: the marker file stores the tag shown. New release, new tag,
// new card; the same one does not come back.
//
// The sibling is novidades.c: same central card, same closing rule.
#include "atualizacao.h"
#include "dados.h"
#include "rede.h"
#include "gfx.h"
#include "botoes.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include "app_id.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif

// Best Nuvio: the feed upstream uses (betternuvio.vercel.app/releases/latest.json)
// announces and installs Better Nuvio builds, not this fork's. The update check
// stays OFF until this fork has its own feed; build with
// -DNV_ATUALIZACAO_URL='"https://.../latest.json"' to turn it back on.
#ifdef NV_ATUALIZACAO_URL
#define AT_URL   NV_ATUALIZACAO_URL
#else
#define AT_URL   ""
#endif
#define AT_ARQ   "atualizacao-vista.txt"
#define AT_PAGINA "https://betternuvio.vercel.app/apps.json"
#define AT_APPID  NV_APP_ID
#define AT_LUNA_PUB "/usr/bin/luna-send-pub"
#define AT_LOG_INST "/tmp/nuvio-instalar.log"
#define AT_HB_DIR   "/media/developer/apps/usr/palm/applications/org.webosbrew.hbchannel"

#define AT_W        1240.0f
#define AT_H         760.0f
#define AT_X        ((NV_TELA_W - AT_W) * 0.5f)
#define AT_Y        ((NV_TELA_H - AT_H) * 0.5f)
#define AT_PAD        64.0f
#define AT_ABRIR_MS   280.0f
#define AT_FECHAR_MS  160.0f
// Stored NOTES lines (section, paragraph or item). It was 14, and with the notes
// not scrolling that did not matter: the card already cut off before. Now the
// notes area scrolls, so the ceiling only protects the buffer.
#define AT_LINHAS_MAX  48
#define AT_LEADING    34.0f
// FIXED FOOTER: the buttons (or the page's address) live in the card's last
// AT_RODAPE_H px and the notes NEVER go down to there. See atualizacao_desenhar.
#define AT_RODAPE_H  132.0f
// One up/down press scrolls three lines of notes.
#define AT_PASSO     (AT_LEADING * 3.0f)
// Lines per item. With scrolling there is no reason to cut an item in the
// middle; the ceiling only keeps a giant paragraph from becoming a wall.
#define AT_ITEM_LINHAS 8

static SDL_mutex *mtx;
static SDL_Thread *fio;
static int disparado, pronto, aberto, mostrado;
static float entrada;
static char tagNova[32];          // "1.0.54", empty if there is nothing newer
static char notas[6144];          // texto ja limpo, linhas separadas por \n
// URL of the release's .ipk. Empty when the release did not attach one (or when
// this target does not know how to install, and then it is not even looked for).
static char ipkUrl[512];
static char ipkHash[80];          // sha256 in hex; empty when the release does not say

// INSTALLING FROM INSIDE THE APP only exists on webOS, and the reason is
// platform-related: here the app runs as ROOT (webosbrew) and reaches luna-send,
// which is what talks to the appInstallService. On Tizen the .wgt lives in an
// isolated browser runtime, with no API to install a widget — there the card
// stays only a notice. On Mac there is nothing to install.
//
// THE CAPTURE NEEDS THE CASE OF THE LG RUNNING ON THE MAC. This card only exists
// when there is a new version, and the branch with buttons and bar only exists
// where there is an installer — that is, photographing it for real would
// require holding a release, a TV and the Homebrew Channel at the same time.
// NV_AT_INSTALA is the only way for the harness to reach that branch; it is NOT
// defined by any product build (see tools/env.sh and tools/arm.sh), only by
// tests/atualizacao_shot.sh.
#if defined(NV_AT_INSTALA)
#define AT_INSTALA NV_AT_INSTALA
#elif !defined(__EMSCRIPTEN__) && !defined(__APPLE__) && !defined(__ANDROID__)
#define AT_INSTALA 1
#else
#define AT_INSTALA 0
#endif

enum { AT_PARADO = 0, AT_BAIXANDO, AT_INSTALANDO, AT_PRONTO, AT_FALHOU };
// How far the installer has gone (0..100) and what step it is on. Both come from
// the service's own log, which publishes `progress` and `statusText` on every
// round — without that the screen would sit on a frozen phrase for two minutes,
// which is exactly the time when the person thinks it hung.
static float instPct;
static char  instPasso[48];
static int estado;
static int foco;                  // 0 = "Atualizar agora", 1 = "Depois"
// SCROLLING THE NOTES. Report from mackojanko (Samsung Tizen 6.0, 1.4.5): "when
// the notice appears I can't scroll down and I don't see the update button". The
// notes of 1.4.4 and 1.4.5 are long, and the drawing loop only stopped STARTING items near the
// footer — the last item, with up to 3 lines, went down over the buttons (and, on
// Tizen, over the address and the "OK to close"), and up/down did nothing. Now
// the footer is fixed, the notes are clipped in the top area and up/down scroll
// that area. `rolarAlvo` is where the remote sent it, `rolar` is where the
// drawing is (it moves toward the target); `notasH` is the height of the whole
// text measured in the previous frame and `vistaH` that of the visible window.
static float rolar, rolarAlvo, notasH, vistaH;
static SDL_Thread *fioInst;

const char *atualizacao_nova(void) { return tagNova; }
int atualizacao_aberta(void) { return aberto; }

// "1.0.54" > "1.0.53"? Compares number by number; what is not a number is 0.
static int maisNova(const char *a, const char *b) {
  while (*a || *b) {
    long na = strtol(a, (char **)&a, 10), nb = strtol(b, (char **)&b, 10);
    if (na != nb) return na > nb;
    if (*a == '.') a++;
    if (*b == '.') b++;
    if (!*a && !*b) break;
    if ((*a && *a != '.' && (*a < '0' || *a > '9')) ||
        (*b && *b != '.' && (*b < '0' || *b > '9'))) break;
  }
  return 0;
}

// Copies the value of the JSON string `chave` decoding escapes for real —
// js_texto swaps \n for a space, and here the LINE BREAK is the structure of the
// notes. \uXXXX becomes a space (emoji in the notes do not deserve a UTF-16
// decoder).
static int textoJson(const char *corpo, const char *chave, char *dst, size_t tam) {
  char busca[64];
  const char *p;
  size_t k = 0;
  snprintf(busca, sizeof busca, "\"%s\":", chave);
  p = strstr(corpo, busca);
  if (!p) return 0;
  p += strlen(busca);
  while (*p == ' ') p++;
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < tam) {
    if (*p == '\\') {
      p++;
      if (*p == 'n') dst[k++] = '\n';
      else if (*p == 'r' || *p == 't') { /* nada */ }
      else if (*p == 'u') { int q; dst[k++] = ' '; for (q = 0; q < 4 && p[1]; q++) p++; }
      else if (*p) dst[k++] = *p;
      if (*p) p++;
      continue;
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return 1;
}

// The .ipk INSIDE assets[]. textoJson finds the FIRST occurrence of a key and
// serves for "tag_name"/"body", which are at the root; here the key repeats once
// per attachment (the .ipk and the .wgt) and what decides is the SUFFIX. Hence
// the loop: it sweeps all occurrences and keeps the one ending in ".ipk".
// SUFFIX OF THE ATTACHMENT THIS BUILD MUST DOWNLOAD.
//
// Since v1.1.0 the release carries TWO .ipk — the normal one and the
// "-highcache" one, which only changes the texture ceiling (NV_TEX_MB_FIXO). The
// package id and the version are the SAME in both, so installing one over the
// other swaps the variant without saying anything.
//
// And that is what was happening: acharIpk returned the FIRST attachment ending
// in ".ipk", and GitHub lists in alphabetical order, where "_arm-highcache.ipk"
// comes before "_arm.ipk" ('-' is less than '.'). That is, "Update now"
// installed the highcache on EVERY LG, including whoever never chose it.
//
// TWO NAMES PER VARIANT, since 20/09/2026. Releases 1.3.1 and 1.3.2 uploaded the
// attachments as "NuvioTV-1.3.N-webos.ipk" / "-webos-highcache.ipk" — a more
// readable name, but "-webos.ipk" does not end in "_arm.ipk", so every normal LG
// was left WITHOUT the "Atualizar agora" (Update now) button for two versions
// (the highcache did not notice: "-webos-highcache.ipk" still ends in
// "-highcache.ipk"). 1.3.3 goes back to the contract name, and this code now
// accepts both so the next pretty name does not break it again. The rule that
// does not change: the normal one NEVER matches a name that has "highcache".
#ifdef NV_TEX_MB_FIXO
#  define AT_SUFIXO "-highcache.ipk"
#  define AT_SUFIXO2 "-highcache.ipk"
#else
#  define AT_SUFIXO "_arm.ipk"
#  define AT_SUFIXO2 "-webos.ipk"
#endif

static int terminaEm(const char *s, size_t n, const char *sufixo) {
  size_t k = strlen(sufixo);
  if (n >= k && !strncmp(s + n - k, sufixo, k)) return 1;
  k = strlen(AT_SUFIXO2);
  return n >= k && !strncmp(s + n - k, AT_SUFIXO2, k);
}

// `sufixo` is mandatory. There is NO fallback for "any .ipk": a release without
// this variant's attachment is a reason NOT to offer the button and to send the
// person to the page — silently switching variants is precisely the defect.
static int acharIpk(const char *corpo, char *dst, size_t tam,
                   char *hash, size_t tamHash, const char *sufixo) {
  const char *p = corpo;
  const char *chave = "\"browser_download_url\":";
  dst[0] = 0;
  if (hash && tamHash) hash[0] = 0;
  while ((p = strstr(p, chave)) != NULL) {
    const char *ini;
    size_t n;
    p += strlen(chave);
    while (*p == ' ') p++;
    if (*p != '"') continue;
    ini = ++p;
    while (*p && *p != '"') p++;
    n = (size_t)(p - ini);
    if (n > 4 && n < tam && terminaEm(ini, n, sufixo)) {
      memcpy(dst, ini, n); dst[n] = 0;
      // THE SAME ATTACHMENT'S SHA-256, and it is mandatory in practice: without it
      // the Homebrew Channel installer compares the computed hash against
      // `undefined` and answers `returnValue: false` with "Invalid file
      // checksum" — MEASURED on C9, and the file even ended up installed, which is
      // worse: success reported as failure.
      //
      // The field comes BEFORE browser_download_url inside the same attachment
      // (the order of GitHub's JSON is ... size, digest, download_count, ...,
      // browser_download_url), so the search goes BACKWARDS from the url. Going
      // forward would pick up the NEXT attachment's digest.
      if (hash && tamHash) {
        const char *d = NULL, *q = corpo;
        while (q < ini) {
          const char *r = strstr(q, "\"digest\":");
          if (!r || r > ini) break;
          d = r; q = r + 8;
        }
        if (d) {
          d = strchr(d + 8, '"');
          if (d) {
            const char *e;
            d++;
            if (!strncmp(d, "sha256:", 7)) d += 7;   // only the hex matters
            e = strchr(d, '"');
            if (e && (size_t)(e - d) < tamHash) {
              memcpy(hash, d, (size_t)(e - d)); hash[e - d] = 0;
            }
          }
        }
      }
      return 1;
    }
  }
  return 0;
}

// Notes Markdown -> screen lines. Returns in `dst`, lines separated by \n.
static void limparNotas(const char *md, char *dst, size_t tam) {
  size_t k = 0;
  const char *p = md;
  int linhas = 0;
  while (*p && k + 2 < tam && linhas < AT_LINHAS_MAX) {
    const char *fim = strchr(p, '\n');
    size_t n = fim ? (size_t)(fim - p) : strlen(p);
    char linha[1024];
    size_t i, j = 0;
    if (n >= sizeof linha) n = sizeof linha - 1;
    memcpy(linha, p, n); linha[n] = 0;
    p = fim ? fim + 1 : p + n;
    // recorta espaco a direita
    while (n > 0 && (linha[n - 1] == ' ' || linha[n - 1] == '\r')) linha[--n] = 0;
    if (!n) continue;
    if (!strncmp(linha, "---", 3)) break;
    if (linha[0] == '#') {
      const char *t = linha;
      while (*t == '#') t++;
      while (*t == ' ') t++;
      // "Notes" is the fixed footer of every release: install, sign.
      if (!strncmp(t, "Notes", 5) || !strncmp(t, "Notas", 5)) break;
      // `t` points inside `linha`: snprintf on the same area has undefined
      // behavior and could corrupt the section title.
      { char titulo[sizeof linha];
        snprintf(titulo, sizeof titulo, "%s", t);
        j = (size_t)snprintf(linha, sizeof linha, "\x01%s", titulo); }
      if (j >= sizeof linha) j = sizeof linha - 1;
    } else {
      char lim[1024];
      const char *s = linha;
      if (*s == '-' || *s == '*') { s++; while (*s == ' ') s++; j = (size_t)snprintf(lim, sizeof lim, "\xe2\x80\xa2 "); }
      for (i = 0; s[i] && j + 4 < sizeof lim; i++) {
        if (s[i] == '*' || s[i] == '`') continue;
        lim[j++] = s[i];
      }
      lim[j] = 0;
      memcpy(linha, lim, j + 1);
    }
    if (k + j + 1 >= tam) break;
    memcpy(dst + k, linha, j); k += j;
    dst[k++] = '\n';
    linhas++;
  }
  dst[k] = 0;
}

static int fioConsulta(void *arg) {
  char *corpo;
  char tag[48] = "", body[8192] = "";
  (void)arg;
  corpo = rede_baixar(AT_URL, 12);
  if (!corpo) { printf("[atualizacao] sem resposta do GitHub\n"); fflush(stdout); }
  else {
    textoJson(corpo, "tag_name", tag, sizeof tag);
    textoJson(corpo, "body", body, sizeof body);
    // With no attachment for this build's variant, ipkUrl stays empty and
    // podeInstalar() returns 0: the card appears with only the page's URL.
    if (AT_INSTALA) acharIpk(corpo, ipkUrl, sizeof ipkUrl, ipkHash, sizeof ipkHash, AT_SUFIXO);
    free(corpo);
  }
  SDL_LockMutex(mtx);
  if (tag[0]) {
    const char *v = tag[0] == 'v' ? tag + 1 : tag;
    if (maisNova(v, NV_VERSAO)) {
      snprintf(tagNova, sizeof tagNova, "%s", v);
      limparNotas(body, notas, sizeof notas);
    }
    printf("[atualizacao] instalada %s, no GitHub %s%s\n", NV_VERSAO, v,
           tagNova[0] ? " -- NOVA" : "");
    fflush(stdout);
  }
  pronto = 1;
  SDL_UnlockMutex(mtx);
  return 0;
}

// TELLS THE SYSTEM TO INSTALL the release's .ipk.
//
// MEASURED ON C9, and it is what brought down the first version of this: the app
// does NOT run as root. The file it writes comes out with uid 5152, and
// `/usr/bin/luna-send` is `-rwx------ root root` — the call died with "can't
// execute 'luna-send': Permission denied" in the nohup log, after already
// downloading 36 MB. Root on this TV is what I have over SSH; the app stays in
// the jail.
//
// What the app can reach: `/usr/bin/luna-send-pub` (-rwxr-xr-x) and, through it,
// the Homebrew Channel service, which THIS one runs as root and exists precisely
// to install ipk. It has the install/uninstall/exec/spawn methods, and install
// accepts `ipkUrl` — so we pass the release URL directly and do not even
// download: it does the downloading, with no 36 MB passing through our heap.
//
// Without the Homebrew Channel installed there is no path at all, and the card
// goes back to being just a notice (see podeInstalar).
static int fioInstalar(void *arg) {
  char cmd[900];
  (void)arg;
  { char extra[110] = "";
    if (ipkHash[0]) snprintf(extra, sizeof extra, ",\"ipkHash\":\"%s\"", ipkHash);
    snprintf(cmd, sizeof cmd,
      "nohup %s -i -f luna://org.webosbrew.hbchannel.service/install "
      "'{\"ipkUrl\":\"%s\"%s,\"subscribe\":true}' "
      "> %s 2>&1 &", AT_LUNA_PUB, ipkUrl, extra, AT_LOG_INST); }
  printf("[atualizacao] instalando %s\n", ipkUrl);
  fflush(stdout);
  if (system(cmd) != 0) {
    SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
    printf("[atualizacao] o instalador nao aceitou o pedido\n"); fflush(stdout);
    return 0;
  }
  // FOLLOWS THE LOG. The service answers by subscribe and luna-send keeps
  // writing each response to the file; reading the file is simpler and more
  // robust than opening the bus here — and the file is only a few KB.
  //
  // 8-minute ceiling: it is ~36 MB on a TV, and going past that is a sign the
  // response is not coming anymore. Without a ceiling the thread would stay
  // alive forever.
  { Uint32 ate = SDL_GetTicks() + 8 * 60 * 1000;
    while (SDL_GetTicks() < ate) {
      FILE *f = fopen(AT_LOG_INST, "rb");
      SDL_Delay(300);
      if (!f) continue;
      { static char buf[8192];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        const char *p, *ult;
        float pct = -1.0f;
        char passo[48] = "";
        int fim = 0, erro = 0;
        fclose(f);
        buf[n] = 0;
        // THE FILE GROWS, so what counts is the LAST occurrence of each field —
        // the first is the start of the download, and would stay frozen.
        for (p = buf, ult = NULL; (p = strstr(p, "\"progress\":")) != NULL; p += 11) ult = p;
        if (ult) pct = (float)atof(ult + 11);
        for (p = buf, ult = NULL; (p = strstr(p, "\"statusText\":")) != NULL; p += 13) ult = p;
        if (ult) {
          const char *ini = strchr(ult + 13, '"');
          if (ini) {
            const char *e = strchr(++ini, '"');
            size_t k = e ? (size_t)(e - ini) : 0;
            if (k && k < sizeof passo) { memcpy(passo, ini, k); passo[k] = 0; }
          }
        }
        if (strstr(buf, "\"finished\": true") || strstr(buf, "\"finished\":true")) fim = 1;
        if (strstr(buf, "\"errorText\"")) erro = 1;
        SDL_LockMutex(mtx);
        if (pct >= 0.0f) instPct = pct;
        if (passo[0]) snprintf(instPasso, sizeof instPasso, "%s", passo);
        if (fim)       estado = AT_PRONTO;
        else if (erro) estado = AT_FALHOU;
        SDL_UnlockMutex(mtx);
        if (fim || erro) {
          printf("[atualizacao] instalador terminou: %s\n", fim ? "ok" : "falhou");
          fflush(stdout);
          return 0;
        } } } }
  SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx);
  printf("[atualizacao] instalador nao respondeu no prazo\n"); fflush(stdout);
  return 0;
}

// 1 when there is something to install: a target that knows how, a release with
// an attached .ipk and no installation in progress.
// The Homebrew Channel must BE on the device: without it the service does not
// exist and the button would promise what does not happen. Checked once, on
// first use.
static int temInstalador(void) {
  static int visto = -1;
  FILE *f;
#if defined(NV_AT_INSTALA)
  // In the harness there is no Homebrew Channel on disk to find; whoever forced
  // AT_INSTALA is saying precisely "stage the TV that has it".
  return NV_AT_INSTALA;
#endif
  if (visto >= 0) return visto;
  f = fopen(AT_HB_DIR "/appinfo.json", "r");
  visto = f != NULL;
  if (f) fclose(f);
  return visto;
}

static int podeInstalar(void) {
  return AT_INSTALA && ipkUrl[0] && estado == AT_PARADO && temInstalador();
}

// How much can scroll: what is left of the notes beyond the window. 0 = it all
// fits.
static float rolarMax(void) {
  float m = notasH - vistaH;
  return m > 0.0f ? m : 0.0f;
}

// Each opening starts at the top of the notes and with focus on the update
// button.
static void reiniciarVista(void) {
  foco = 0;
  rolar = rolarAlvo = 0.0f;
}

void atualizacao_verificar(void) {
  if (disparado) return;
  disparado = 1;
  if (!mtx) mtx = SDL_CreateMutex();
  if (!AT_URL[0]) return;  // no feed of our own yet: never check upstream
  fio = SDL_CreateThread(fioConsulta, "nv-atualizacao", NULL);
  if (fio) SDL_DetachThread(fio);
}

void atualizacao_mostrar_se_houver(void) {
  char *visto;
  if (mostrado || aberto) return;
  SDL_LockMutex(mtx);
  if (!pronto || !tagNova[0]) { SDL_UnlockMutex(mtx); return; }
  SDL_UnlockMutex(mtx);
  mostrado = 1;
  visto = dados_ler(AT_ARQ);
  if (visto) {
    int igual = !strncmp(visto, tagNova, strlen(tagNova)) &&
                (visto[strlen(tagNova)] == '\n' || visto[strlen(tagNova)] == 0);
    free(visto);
    if (igual) return;
  }
  aberto = 1;
  reiniciarVista();
}

// Closes and NOTES the version seen: the card is once per tag.
static void fechar(void) {
  char s[40];
  aberto = 0;
  snprintf(s, sizeof s, "%s\n", tagNova);
  dados_gravar(AT_ARQ, s);
}

void atualizacao_abrir(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (tagNova[0]) { aberto = 1; mostrado = 1; reiniciarVista(); }
  SDL_UnlockMutex(mtx);
}

void atualizacao_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // BACK always closes, even during the download: whoever gave up midway is not
  // stuck staring at a bar. The thread ends on its own and, if it does get to
  // install, the system kills the app anyway.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { fechar(); return; }
  // UP/DOWN SCROLL THE NOTES, in any state (including downloading): the footer
  // does not depend on them, so scrolling never takes the button off screen.
  if (k == SDLK_UP || k == SDLK_DOWN) {
    rolarAlvo += k == SDLK_DOWN ? AT_PASSO : -AT_PASSO;
    if (rolarAlvo > rolarMax()) rolarAlvo = rolarMax();
    if (rolarAlvo < 0.0f) rolarAlvo = 0.0f;
    return;
  }
  if (estado == AT_INSTALANDO) return;
  if (podeInstalar() && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    foco = k == SDLK_LEFT ? 0 : 1;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_DELETE) {
    if (podeInstalar() && foco == 0) {
      SDL_Thread *t;
      SDL_LockMutex(mtx); estado = AT_INSTALANDO; SDL_UnlockMutex(mtx);
      t = SDL_CreateThread(fioInstalar, "nv-instalar", NULL);
      if (t) { SDL_DetachThread(t); fioInst = t; }
      else { SDL_LockMutex(mtx); estado = AT_FALHOU; SDL_UnlockMutex(mtx); }
      return;
    }
    fechar();
  }
}

void atualizacao_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (!aberto && entrada < 0.002f) { entrada = 0.0f; return; }
  entrada = anim_rampa(entrada, aberto ? 1.0f : 0.0f, dt,
                       aberto ? AT_ABRIR_MS : AT_FECHAR_MS);
  // Smooth scrolling, but short (~120 ms to arrive): whoever holds the arrow
  // wants to see the text move, not wait.
  { float d = rolarAlvo - rolar, f = dt * 1000.0f / 120.0f;
    if (f > 1.0f) f = 1.0f;
    rolar = (d > -0.5f && d < 0.5f) ? rolarAlvo : rolar + d * f; }
}

void atualizacao_desenhar(Uint32 agora) {
  float a = anim_suave(entrada), dy, y, x, w;
  char buf[160];
  const char *p;
  (void)agora;
  if (entrada < 0.002f) return;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.72f * entrada);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners by the
  // shorter side (the height), translucent background and ONE diffuse light in
  // the highlight color coming in from the top-left corner, attached to the
  // card's corners (GFX_LUZ). With the full-screen veil already paid for, the
  // light is the second and last large layer of this screen.
  { GfxRect c = { AT_X, AT_Y + dy, AT_W, AT_H };
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_cor(c, 28.0f / AT_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_luz_canto(c, 28.0f / AT_H, AT_H * 0.1f, -AT_H * 0.1f, AT_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_recorte(AT_X, AT_Y + dy, AT_W, AT_H); }

  x = AT_X + AT_PAD; w = AT_W - 2.0f * AT_PAD;
  y = AT_Y + dy + 56.0f;
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("ATUALIZAÇÃO DISPONÍVEL"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, x, y, a * 0.92f); }
  y += 30.0f;
  snprintf(buf, sizeof buf, i18n("Better Nuvio %s"), tagNova);
  { TxtLinha t = txt_linha(TXT_TITULO1, buf, 246, 247, 252, 255);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 6.0f; }
  // THE VARIANT ON THE CARD. Without this the person reads "You are on 1.1.2" and
  // lands on a page with two .ipk files, not knowing which one is theirs.
#ifdef NV_TEX_MB_FIXO
  snprintf(buf, sizeof buf, i18n("Você está na %s · cache grande"), NV_VERSAO);
#else
  snprintf(buf, sizeof buf, i18n("Você está na %s"), NV_VERSAO);
#endif
  { TxtLinha t = txt_linha(TXT_CAPTION, buf, 176, 180, 190, 255);
    txt_desenhar_alpha(t, x, y, a * 0.9f); y += t.h + 28.0f; }

  // NOTES, line by line; \x01 marks a section. Fixed window between the header
  // and the footer, clipped: what does not fit is left for scrolling, never on
  // top of the buttons. The total height comes from the drawing itself and
  // applies to the next frame (the text does not change while the card is open).
  { float topo = y, base = AT_Y + dy + AT_H - AT_RODAPE_H, y0;
  vistaH = base - topo;
  if (rolarAlvo > rolarMax()) rolarAlvo = rolarMax();
  if (rolar > rolarMax()) rolar = rolarMax();
  gfx_recorte(AT_X, topo, AT_W, vistaH);
  y = y0 = topo - rolar;
  p = notas;
  while (*p) {
    const char *fim = strchr(p, '\n');
    size_t n = fim ? (size_t)(fim - p) : strlen(p);
    char linha[512];
    if (n >= sizeof linha) n = sizeof linha - 1;
    memcpy(linha, p, n); linha[n] = 0;
    p = fim ? fim + 1 : p + n;
    if (linha[0] == '\x01') {
      y += 10.0f;
      { TxtLinha t = txt_linha(TXT_CALLOUT, i18n(linha + 1), 246, 247, 252, 255);
        txt_desenhar_alpha(t, x, y, a); y += t.h + 10.0f; }
    } else {
      y += txt_bloco(TXT_BODY, linha, 200, 204, 214, x, y, w, AT_LEADING,
                     a * 0.95f, AT_ITEM_LINHAS) + 10.0f;
    }
  }
  notasH = y - y0;
  // HINT THAT THERE IS MORE: the end of the window fades into the bottom of the
  // card (instead of cutting a line in half) and a thin track on the right shows
  // where you are.
  if (rolarMax() > 0.5f) {
    float ar, ag, ab, tH = vistaH - 16.0f, pH, pY;
    if (rolar < rolarMax() - 0.5f) {
      GfxRect veu = { AT_X, base - 72.0f, AT_W, 72.0f };
      gfx_rect(veu, 0, GFX_VEU_BAIXO, 0, 0, 0, 0.0f, 0.055f, 0.058f, 0.068f, a);
    }
    gfx_recorte(AT_X, AT_Y + dy, AT_W, AT_H);
    ajustes_acento(&ar, &ag, &ab);
    pH = tH * vistaH / notasH;
    if (pH < 40.0f) pH = 40.0f;
    pY = topo + 8.0f + (tH - pH) * (rolar / rolarMax());
    // The SDF radius is relative to HEIGHT: NV_RAIO_PILL on an upright track turns
    // into a lens. Half the width over the height is what gives the pill.
    gfx_cor((GfxRect){ AT_X + AT_W - 30.0f, topo + 8.0f, 6.0f, tH },
            3.0f / tH, 1.0f, 1.0f, 1.0f, 0.12f * a);
    gfx_cor((GfxRect){ AT_X + AT_W - 30.0f, pY, 6.0f, pH },
            3.0f / pH, ar, ag, ab, 0.9f * a);
  }
  gfx_recorte(AT_X, AT_Y + dy, AT_W, AT_H); }

  // FOOTER. Where there is a way to install, it becomes two buttons; where there
  // is not, it stays as the page address, the only useful thing to say. FIXED
  // position, below the notes window: however long they are, the button is
  // always on screen.
  y = AT_Y + dy + AT_H - 96.0f;
  if (estado == AT_INSTALANDO || estado == AT_PRONTO) {
    // BAR AND PERCENTAGE, not a static sentence. The number and the step come from
    // the installer itself (progress/statusText); until it has said anything the
    // bar stays empty instead of inventing motion.
    float pct, larg = w * 0.62f;
    char passo[48];
    SDL_LockMutex(mtx);
    pct = estado == AT_PRONTO ? 100.0f : instPct;
    snprintf(passo, sizeof passo, "%s", instPasso);
    SDL_UnlockMutex(mtx);
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    { const char *msg = estado == AT_PRONTO
        ? i18n("Atualizado. Feche e abra o app para usar.")
        : (!strncmp(passo, "Verif", 5) ? i18n("Conferindo o arquivo...")
        : (!strncmp(passo, "Install", 7) ? i18n("Instalando...")
        :  i18n("Baixando a atualização...")));
      TxtLinha t = txt_linha(TXT_CALLOUT, msg, 232, 236, 246, 255);
      txt_desenhar_alpha(t, x, y, a); }
    { GfxRect trilho = { x, y + 46.0f, larg, 10.0f };
      GfxRect cheio  = { x, y + 46.0f, larg * (pct / 100.0f), 10.0f };
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor(trilho, NV_RAIO_PILL, 1.0f, 1.0f, 1.0f, 0.14f * a);
      // Less than half a bar height is not drawn: a 2 px rectangle with a rounded
      // corner becomes a crooked little dot at the left edge.
      if (cheio.w > 12.0f) gfx_cor(cheio, NV_RAIO_PILL, ar, ag, ab, a);
      { char n[16];
        TxtLinha t;
        snprintf(n, sizeof n, "%d%%", (int)(pct + 0.5f));
        t = txt_linha(TXT_CAPTION, n, 200, 204, 214, 255);
        txt_desenhar_alpha(t, x + larg + 20.0f, y + 40.0f, a * 0.95f); } }
  } else if (podeInstalar()) {
    const char *rot[2];
    float bx = x;
    int i;
    rot[0] = i18n("Atualizar agora");
    rot[1] = i18n("Depois");
    // THE TABLE PILL (botoes.h): "Atualizar agora" is the primary (72 px,
    // filled), "Depois" the secondary (56 px, outline), aligned by the base.
    for (i = 0; i < 2; i++) {
      int primario = (i == 0);
      float h = primario ? BOTAO_H_PRIMARIO : BOTAO_H_SECUNDARIO;
      GfxRect b = { bx, y + (BOTAO_H_PRIMARIO - h), botao_largura(rot[i], NULL, primario), h };
      botao_pilula(b, rot[i], NULL, i == foco ? 1.0f : 0.0f, primario, 0, a);
      bx += b.w + BOTAO_GAP;
    }
  } else {
    TxtLinha t = txt_linha(TXT_CAPTION,
        estado == AT_FALHOU ? i18n("Não foi possível atualizar por aqui.") : AT_PAGINA,
        176, 180, 190, 255);
    txt_desenhar_alpha(t, x, y + 16.0f, a * 0.9f);
  }
  if (estado != AT_INSTALANDO && estado != AT_PRONTO) {
    int mais = rolarMax() > 0.5f;
    TxtLinha t = txt_linha(TXT_CAPTION2,
        podeInstalar()
          ? (mais ? i18n("↑ ↓  Mais notas   ·   Voltar para fechar") : i18n("Voltar para fechar"))
          : (mais ? i18n("↑ ↓  Mais notas   ·   OK para fechar") : i18n("OK para fechar")),
        150, 154, 165, 255);
    txt_desenhar_alpha(t, AT_X + AT_W - AT_PAD - t.w, y + 24.0f, a * 0.85f);
  }
  gfx_sem_recorte();
}
