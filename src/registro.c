#include "registro.h"
#include "dados.h"
#include "gfx.h"
#include "text.h"
#include "idioma.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// RED KEY ON webOS: 486, CHECKED in the header of the SDK that builds the ARM
// target (SDL_webOS.h: SDL_WEBOS_SCANCODE_RED 486, in the same table from which
// layout.h took BACK=482 and BLUE=489). It is not in layout.h because this file
// does not own it; if one day blue and red end up side by side, the right place
// for both is there.
//
// What was NOT checked: whether the key reaches the app on the device. BACK
// needed a hint of its own at window creation (SDL_WEBOS_ACCESS_POLICY_KEYS_BACK)
// so as not to be swallowed by the compositor; for the colored keys there is no
// equivalent hint in SDL_webOS.h, and the profile shortcut in app.c already
// bets that BLUE arrives. If red does not open the panel on the LG TV, the most
// likely cause is that and not the number.
#define REG_SCANCODE_VERMELHA 486

// THE SAME key has to exist without a TV remote: on the Mac there is no red,
// and on Tizen red is translated by the shell (keyCode 403 -> F9) because the
// keyCode of the Samsung colored keys does not exist in the SDL table. F9 and
// not a letter: the panel is routed BEFORE all screens, and a letter would open
// the panel in the middle of someone typing in the search.
#define REG_TECLA_TECLADO SDLK_F9

// How many bytes from the END of the file are read, and how many lines are
// kept. Reading the whole file would get worse with every minute the app is
// open, and what matters is always the end. 40 KB covers the ring's 200 lines
// even when all of them are long.
//
// REG_COL is 320 and not the width that FITS on the screen (~165 characters at
// 21px): keeping the whole line is what lets ehFalha find the "<<< SEM
// PERSISTENCIA" that lives at the END of the FPS line, which is the longest in
// the app. The line is cut on DISPLAY (txt_linha_corta), not in storage — and
// that way the red mark shows up even when the text that caused it does not
// fit.
#define REG_JANELA 40960
#define REG_MAX    200
#define REG_COL    320

// Geometry. A generous margin on purpose: on a TV with overscan a strip at the
// edges does not show, and a panel meant to be PHOTOGRAPHED cannot have its
// first column cut off.
#define REG_X    56.0f
#define REG_Y    44.0f
#define REG_W    (NV_TELA_W - REG_X * 2.0f)
#define REG_H    (NV_TELA_H - REG_Y * 2.0f)
#define REG_PAD  26.0f
#define REG_LINHA_H 26.0f
// 32 and not 34, and the difference was SEEN on the C9 screen.
//
// 34 is the number the Tizen DOM panel keeps and it fit the height
// calculation — but the calculation forgot the help footer, which is drawn
// anchored to the BOTTOM of the card. With 34 the last log line ended 4 px
// before it: it does not quite overlap, and in the TV photo the two read as a
// single blur, which is precisely what a panel meant to be photographed cannot
// do. 32 gives back 52 px of slack and costs two lines.
//
// 21px body with 26 line height is still the smallest that can still be read in
// a photo of the TV — the original measurement got that right.
#define REG_VISIVEIS 32

static int aberto;
static int aviso;
static int avisoDecidido;
// The release of the SAME press that opened/closed something here. A TRAP
// ALREADY PAID FOR IN THIS REPO: the sidebar (menu.c) decides on KEYDOWN and
// closes right there; the KEYUP of the same press arrives when it has already
// closed and leaks to the home, which opened a movie (issue #8). Every time
// this module acts on a KEYDOWN it stores the key and swallows the matching
// KEYUP.
//
// SYM AND SCANCODE, both. The webOS colored keys arrive by SCANCODE and their
// sym is probably SDLK_UNKNOWN (0) — storing only the sym would leave precisely
// the red key's press leaking, which is the only press this module handles on
// every screen.
static SDL_Keycode soltarSym;
static int soltarScan = -1;

static void engolirSoltura(const SDL_Event *e) {
  soltarSym  = e->key.keysym.sym;
  soltarScan = e->key.keysym.scancode;
}

static char anel[REG_MAX][REG_COL];
static int  nLin, ini;
static int  desloc;          // primeira linha visivel
static int  semFonte;        // 1 = there is nowhere to read from in this build

static char cru[REG_JANELA + 1];

const char *registro_arquivo(void) {
#ifdef __EMSCRIPTEN__
  // There is no useful file in the browser: the "file system" is MEMFS, it dies
  // on every reload, and the log is already in the console. Returning NULL makes
  // main.c skip the freopen, which is exactly what it already did for
  // NV_SEM_WEBOS.
  return NULL;
#else
  static char caminho[256];
  static int resolvido;
  if (!resolvido) {
    const char *env = getenv("NUVIO_LOG");
    resolvido = 1;
    if (env && env[0]) snprintf(caminho, sizeof caminho, "%s", env);
#if defined(__APPLE__) || defined(__ANDROID__)
    // On the Mac the log goes to the TERMINAL and stays that way: redirecting by
    // default would leave the preview mute for whoever is running tools/mac.sh,
    // which is the normal way of working here. To exercise the panel in the
    // preview:
    //     NUVIO_LOG=/tmp/nuvio.log bash tools/mac.sh
    else caminho[0] = 0;
#else
    else snprintf(caminho, sizeof caminho, "/tmp/nuvio.log");
#endif
  }
  return caminho[0] ? caminho : NULL;
#endif
}

// Cuts the URL at the HOST. See the privacy note at the top of registro.h: the
// debrid key travels in the URL's PATH, and this panel shows up on the living
// room TV.
//
// It only masks when the path is 4 bytes or more, which is the size of "/…" in
// UTF-8: that way the substitution never grows the line and the memmove always
// moves left. A path of 1 to 3 bytes holds no credential.
static void mascarar(char *s) {
  char *p = s;
  while ((p = strstr(p, "://")) != NULL) {
    char *h = p + 3, *fim;
    while (*h && *h != '/' && *h != '?' && *h != ' ') h++;
    if (*h != '/' && *h != '?') { p = h; continue; }
    fim = h;
    while (*fim && *fim != ' ') fim++;
    if (fim - h < 4) { p = fim; continue; }
    memmove(h + 4, fim, strlen(fim) + 1);
    memcpy(h, "/\xe2\x80\xa6", 4);
    p = h + 4;
  }
}

// Cuts UTF-8 garbage at the END. snprintf truncates by BYTE, and a log line
// carries an accented title ("[app] assistido marcado: Coração..."): cut in the
// middle of a character, the invalid sequence reaches SDL_ttf, which returns an
// EMPTY line — the whole line is lost to save one character.
static void aparaUtf8(char *s) {
  size_t n = strlen(s), i;
  unsigned char c;
  int quer;
  if (!n) return;
  i = n;
  while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80 && n - i < 3) i--;
  if (i == 0) return;
  c = (unsigned char)s[i - 1];
  quer = c < 0x80 ? 1
       : (c & 0xE0) == 0xC0 ? 2
       : (c & 0xF0) == 0xE0 ? 3
       : (c & 0xF8) == 0xF0 ? 4 : 1;
  if ((int)(n - i + 1) < quer) s[i - 1] = 0;
}

static void empurrar(const char *s) {
  int i = (ini + nLin) % REG_MAX;
  if (nLin == REG_MAX) { i = ini; ini = (ini + 1) % REG_MAX; }
  else nLin++;
  snprintf(anel[i], REG_COL, "%s", s);
  aparaUtf8(anel[i]);
  mascarar(anel[i]);
}

static const char *linhaDe(int k) { return anel[(ini + k) % REG_MAX]; }

// Splits the block read into lines. `parcial` = the first line may be cut in
// the middle (the file was read from the end, not from the start) and is
// therefore discarded — half a log line confuses more than it helps.
static void fatiar(char *texto, int parcial) {
  char *p = texto, *q;
  nLin = 0; ini = 0;
  if (parcial) {
    q = strchr(p, '\n');
    if (!q) return;
    p = q + 1;
  }
  while (*p) {
    q = strchr(p, '\n');
    if (q) *q = 0;
    { char *fim = p + strlen(p);
      while (fim > p && (fim[-1] == '\r' || fim[-1] == ' ')) *--fim = 0; }
    if (*p) empurrar(p);
    if (!q) break;
    p = q + 1;
  }
}

#ifdef __EMSCRIPTEN__
// The lines that the shell (tools/tizen-shell.html) keeps as plain text. It is
// the same list that feeds the DOM panel: there is no second capture here, only
// a second way of SHOWING.
//
// slice(-180) because what matters is the end, and because stringToUTF8 cuts
// the TAIL when the buffer does not fit — cutting the start in JS leaves in C
// exactly the last lines, which are the ones of the defect.
// Returns -1 when the list does not even exist (old shell, or the page served
// without tools/tizen-shell.html) and 0 when it exists and is empty: they are
// two different states and the panel writes different messages for each.
EM_JS(int, nv_registro_js, (char *dst, int tam), {
  try {
    var a = (typeof window !== "undefined") ? window.__nvLinhas : null;
    if (!a) return -1;
    if (!a.length) return 0;
    var t = a.slice(-180).join("\n");
    if (t.length > tam - 8) t = t.slice(-(tam - 8));
    stringToUTF8(t, dst, tam);
    return 1;
  } catch (e) { return 0; }
});
#endif

static void carregar(void) {
  nLin = 0; ini = 0; desloc = 0; semFonte = 0;
#ifdef __EMSCRIPTEN__
  { int r;
    cru[0] = 0;
    r = nv_registro_js(cru, (int)sizeof cru);
    if (r <= 0) { semFonte = (r < 0); return; }
    fatiar(cru, 0); }
#else
  { const char *caminho = registro_arquivo();
    FILE *f;
    long tam, comeco;
    size_t n;
    if (!caminho) { semFonte = 1; return; }
    f = fopen(caminho, "rb");
    if (!f) { semFonte = 1; return; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); semFonte = 1; return; }
    tam = ftell(f);
    if (tam < 0) { fclose(f); semFonte = 1; return; }
    comeco = tam > (long)REG_JANELA ? tam - (long)REG_JANELA : 0;
    fseek(f, comeco, SEEK_SET);
    n = fread(cru, 1, REG_JANELA, f);
    cru[n] = 0;
    fclose(f);
    fatiar(cru, comeco > 0); }
#endif
  // Opens at the END. The defect is in the last line, never the first, and
  // scrolling 200 lines with the D-pad to get there would throw the whole panel
  // away.
  desloc = nLin > REG_VISIVEIS ? nLin - REG_VISIVEIS : 0;
}

static void rolar(int n) {
  int max = nLin > REG_VISIVEIS ? nLin - REG_VISIVEIS : 0;
  desloc += n;
  if (desloc > max) desloc = max;
  if (desloc < 0) desloc = 0;
}

int registro_aberto(void) { return aberto; }

static void fecharAviso(void) {
  if (!aviso) return;
  aviso = 0;
  // Saves AFTER it has been seen, not on opening: if the app dies with the card
  // on screen, the person sees the notice again — which is right. Without a
  // writable folder (dados_dir() empty) this is a no-op and the notice returns
  // on the next startup; that is honest, and the log already said why there is
  // no folder.
  dados_gravar("aviso-log.txt", "1\n");
}

void registro_aviso_primeira_vez(void) {
  char *s;
  if (avisoDecidido) return;
  avisoDecidido = 1;
  s = dados_ler("aviso-log.txt");
  if (s) { free(s); return; }
  aviso = 1;
}

static int ehAlternar(const SDL_Event *e) {
  if (e->key.repeat) return 0;
  if (e->key.keysym.sym == REG_TECLA_TECLADO) return 1;
  // BLUE (489) is left out on purpose: it is already the profile shortcut in
  // app.c, and stealing the key here would silently kill that shortcut.
  if (e->key.keysym.scancode == REG_SCANCODE_VERMELHA) return 1;
  return 0;
}

static int ehVoltar(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  // webOS's BACK already arrives normalized as AC_BACK (main.c), and the Samsung
  // remote's Return too — the shell translates 10009 into Escape and main.c
  // converts it.
  return k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
         e->key.keysym.scancode == NV_SCANCODE_BACK;
}

int registro_evento(const SDL_Event *e) {
  int ehTecla = (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP ||
                 e->type == SDL_TEXTINPUT);

  if (e->type == SDL_KEYUP &&
      ((soltarSym && e->key.keysym.sym == soltarSym) ||
       (soltarScan >= 0 && (int)e->key.keysym.scancode == soltarScan))) {
    soltarSym = 0;
    soltarScan = -1;
    return 1;
  }

  if (e->type == SDL_KEYDOWN && ehAlternar(e)) {
    // Whoever makes the gesture no longer needs the notice that teaches it.
    fecharAviso();
    if (aberto) aberto = 0;
    else { aberto = 1; carregar(); }
    engolirSoltura(e);
    return 1;
  }

  if (!aberto && aviso) {
    // CARD, not a screen: ANY key dismisses it, and the key dies here. A key lost
    // once in a lifetime is less of a nuisance than a card that stays while the
    // focus moves behind it.
    if (e->type == SDL_KEYDOWN) { fecharAviso(); engolirSoltura(e); return 1; }
    return ehTecla;
  }

  if (!aberto) return 0;

  // From here down the panel is MODAL: no key reaches the screen behind.
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if (k == SDLK_UP) rolar(-1);
    else if (k == SDLK_DOWN) rolar(1);
    else if (k == SDLK_LEFT || k == SDLK_PAGEUP) rolar(-REG_VISIVEIS);
    else if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN) rolar(REG_VISIVEIS);
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      carregar();
      engolirSoltura(e);
    } else if (ehVoltar(e)) {
      aberto = 0;
      engolirSoltura(e);
    }
    return 1;
  }
  return ehTecla;
}

// A line that deserves the error color. Six searches per VISIBLE line, and only
// with the panel open — the Tizen DOM panel already marks errors in red and
// reading a PHOTO of the screen depends on that: in a wall of 34 monochrome
// lines nobody finds the one that matters.
//
// It is a heuristic, not a classification: C does not know which printf was an
// error. A title with "erro" in the name ("Homem de Ferro") comes out red
// without being a failure. A false positive here costs one extra colored line;
// a false negative would cost the defect's line slipping by unnoticed in a
// photo.
static int ehFalha(const char *s) {
  return strstr(s, "<<<") || strstr(s, "FALH") || strstr(s, "falh") ||
         strstr(s, "erro") || strstr(s, "Erro") || strstr(s, "ERRO");
}

static void desenhaPainel(void) {
  GfxRect cartao = { REG_X, REG_Y, REG_W, REG_H };
  float x = REG_X + REG_PAD;
  float larg = REG_W - REG_PAD * 2.0f;
  float y;
  TxtLinha l;
  char t[96];
  int i, fim;

  // Alpha 0.94 and not 1.0: you can see there is an app behind without the text
  // losing contrast. app.c does NOT paint the interface underneath while this is
  // open (two full-screen layers bring down the TV's GPU), so what shows behind
  // is the frame's clear color.
  gfx_cor(cartao, 0.02f, 0.0f, 0.0f, 0.0f, 0.94f);

  l = txt_linha(TXT_CAPTION2, "Registro do app", 184, 245, 192, 255);
  txt_desenhar(l, x, REG_Y + 20.0f);

  fim = desloc + REG_VISIVEIS;
  if (fim > nLin) fim = nLin;
  snprintf(t, sizeof t, i18n("linhas %d-%d de %d"),
           nLin ? desloc + 1 : 0, fim, nLin);
  { TxtLinha p = txt_linha(TXT_CAPTION2, t, 150, 152, 160, 255);
    txt_desenhar(p, REG_X + REG_W - REG_PAD - p.w, REG_Y + 20.0f); }

  y = REG_Y + 20.0f + l.h + 16.0f;

  if (!nLin) {
    // Absence shows up as absence, and each absence has its own sentence: "there
    // is no line yet" and "there is nowhere to read from" are different problems,
    // and a panel that merges the two sends you looking in the wrong place.
    const char *msg;
    if (!semFonte) msg = "Nenhuma linha de log ainda.";
#ifdef __EMSCRIPTEN__
    else msg = "A página não expôs as linhas do log. O log completo continua "
               "no console do navegador.";
#else
    else msg = "Esta versão manda o log para o terminal, não para um arquivo. "
               "Para ler aqui, rode com NUVIO_LOG apontando para um arquivo.";
#endif
    txt_bloco(TXT_CAPTION, msg, 183, 186, 194, x, y, larg, 32.0f, 1.0f, 3);
  }
  for (i = desloc; i < fim; i++) {
    const char *s = linhaDe(i);
    int falha = ehFalha(s);
    // txt_linha_corta and not txt_linha: a log line has no guaranteed length, and
    // a 320-character texture would exceed the panel width (and the old GPU's
    // texture ceiling) without saying anything.
    l = txt_linha_corta(TXT_CAPTION2, s,
                        falha ? 255 : 184, falha ? 139 : 245, falha ? 122 : 192,
                        255, larg);
    txt_desenhar(l, x, y);
    y += REG_LINHA_H;
  }

  l = txt_linha(TXT_CAPTION2,
                "↑ ↓  rolar   ·   ← →  página   ·   OK  atualizar   ·   Voltar  fechar",
                150, 152, 160, 255);
  txt_desenhar(l, x, REG_Y + REG_H - REG_PAD - l.h);
}

// The notice text changes per MANUFACTURER, and the app knows which target it
// is on: the Tizen target is always Emscripten, and the rest is webOS (or the
// Mac, which is its preview). Showing both instructions together would force
// the person to work out which one is theirs — and a wrong instruction about
// their own remote is worse than no instruction.
//
// WHAT THESE SENTENCES CLAIM, and why. On the Samsung remote it was checked
// that the colors are not physical buttons on the newer models: they share the
// button below the power button with the numbers, and show up in a row on the
// screen after pressing it (sources diverge between "hold" and "press several
// times", so the sentence covers both). On the LG remote it was NOT possible to
// confirm on which models the row of colored keys exists — each year's Magic
// Remote has a different design — and that is why the sentence says the red is
// in that row "when the remote has one", without promising that it does.
static void desenhaAviso(void) {
  const float w = 1180.0f, h = 348.0f;
  GfxRect cartao = { (NV_TELA_W - w) * 0.5f, NV_TELA_H - NV_MARGEM_Y - h, w, h };
  float x = cartao.x + 34.0f;
  float larg = w - 68.0f;
  float y = cartao.y + 34.0f;
  TxtLinha l;

  gfx_cor(cartao, 0.05f, 0.043f, 0.047f, 0.055f, 0.97f);

  l = txt_linha(TXT_HEADLINE, "Ver o registro do app na TV", 255, 255, 255, 255);
  txt_desenhar(l, x, y);
  y += l.h + 22.0f;

  y += txt_bloco(TXT_BODY,
#ifdef __EMSCRIPTEN__
                 "Aperte o botão vermelho do controle para abrir e fechar o "
                 "registro. Nos controles Samsung novos o vermelho não é um "
                 "botão: aperte (ou segure) o botão de números e cores, abaixo "
                 "do liga-desliga, até a fileira de cores aparecer na tela.",
#else
                 "Aperte o botão vermelho do controle para abrir e fechar o "
                 "registro. No controle da LG ele fica na fileira de botões "
                 "coloridos, quando o controle tiver essa fileira.",
#endif
                 232, 234, 240, x, y, larg, 34.0f, 1.0f, 4);
  y += 16.0f;

  y += txt_bloco(TXT_CAPTION2,
#ifdef __EMSCRIPTEN__
                 "Na TV da LG é o botão vermelho do controle. Se a tela "
                 "congelar e o vermelho não responder, o botão verde mostra o "
                 "painel de arranque.",
#else
                 "Na TV da Samsung o vermelho sai do botão de números e cores, "
                 "abaixo do liga-desliga.",
#endif
                 150, 152, 160, x, y, larg, 28.0f, 1.0f, 3);
  y += 16.0f;

  l = txt_linha(TXT_CAPTION2, "OK ou Voltar para fechar este aviso",
                183, 186, 194, 255);
  txt_desenhar(l, x, y);
}

void registro_desenhar(void) {
  if (!aberto && !aviso) return;
  // CLIP TURNED OFF BEFORE DRAWING. Every caller of gfx_recorte balances it
  // with gfx_sem_recorte, but that is an invariant nobody checks — and
  // main.c already pays one call per frame for the same reason before glClear.
  // Here it matters even more: if a screen forgot to leave the clip on, the only
  // symptom would be the DIAGNOSTIC panel not appearing, which sends you looking
  // for the defect in the wrong place. One call, and only with the panel up.
  gfx_sem_recorte();
  if (aberto) desenhaPainel();
  else desenhaAviso();
}
