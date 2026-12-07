// See campo.h: one plain text field filled by the TV's own keyboard.
#include "campo.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include <stdio.h>
#include <string.h>

#define CP_W     1100.0f
#define CP_H      420.0f
#define CP_PAD     48.0f
#define CP_CAMPO_H 84.0f
#define CP_BTN_W  220.0f
#define CP_BTN_H   64.0f

static int   aberto, resultado, foco;          // foco: 0 field, 1 Save, 2 Cancel
static int   secreto;
static float anim;
static char  texto[CAMPO_MAX + 1], titulo[96], dica[200];
// Text being composed by the keyboard (SDL_TEXTEDITING) and not committed yet.
// Some TV keyboards only ever send this; it counts as typed when saving.
static char  composto[CAMPO_MAX + 1];
static int   maxN;
static int   tipoVisto[4];
// A desktop keyboard sends KEYDOWN 'a' and then TEXTINPUT "a" for one press;
// the key path types it and the matching text right after is skipped.
static char  ultimaTecla;
static Uint32 ultimaTeclaEm;   // which input paths the keyboard used, for the log

static void teclado(int ligar) {
  if (ligar) {
    SDL_Rect r = { (int)((NV_TELA_W - CP_W) * 0.5f + CP_PAD),
                   (int)((NV_TELA_H - CP_H) * 0.5f + 150.0f),
                   (int)(CP_W - CP_PAD * 2.0f), (int)CP_CAMPO_H };
    SDL_SetTextInputRect(&r);
    SDL_StartTextInput();
  } else if (SDL_IsTextInputActive()) {
    SDL_StopTextInput();
  }
}

void campo_abrir(const char *t, const char *d, int max, int ocultar) {
  aberto = 1; resultado = CAMPO_NADA; foco = 0; secreto = ocultar;
  texto[0] = composto[0] = 0;
  memset(tipoVisto, 0, sizeof tipoVisto);
  maxN = max > 0 && max <= CAMPO_MAX ? max : CAMPO_MAX;
  snprintf(titulo, sizeof titulo, "%s", t ? t : "");
  snprintf(dica, sizeof dica, "%s", d ? d : "");
  teclado(1);
  printf("[campo] aberto (max %d), teclado da TV pedido\n", maxN);
  fflush(stdout);
}

int campo_aberto(void) { return aberto; }
int campo_resultado(void) { int r = resultado; resultado = CAMPO_NADA; return r; }
const char *campo_texto(void) { return texto; }

static void anexar(const char *s) {
  size_t n = strlen(texto);
  for (; s && *s && n < (size_t)maxN; s++)
    if ((unsigned char)*s >= 32 && *s != 127) texto[n++] = *s;
  texto[n] = 0;
}
static void apagarUm(void) {
  size_t n = strlen(texto);
  // Whole UTF-8 character, not one byte of it.
  while (n > 0 && ((unsigned char)texto[n - 1] & 0xC0) == 0x80) n--;
  if (n > 0) n--;
  texto[n] = 0;
}
static void fechar(int r) {
  if (r == CAMPO_PRONTO && composto[0]) { anexar(composto); composto[0] = 0; }
  aberto = 0; resultado = r;
  teclado(0);
  printf("[campo] fechado: %s, %d caracteres (textinput=%d editing=%d teclas=%d)\n",
         r == CAMPO_PRONTO ? "salvar" : "cancelar", (int)strlen(texto),
         tipoVisto[1], tipoVisto[2], tipoVisto[3]);
  fflush(stdout);
}
static void visto(int i) {
  if (!tipoVisto[i]) {
    printf("[campo] teclado entrega por %s\n",
           i == 1 ? "SDL_TEXTINPUT" : i == 2 ? "SDL_TEXTEDITING" : "SDL_KEYDOWN");
    fflush(stdout);
  }
  tipoVisto[i]++;
}

void campo_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto) return;
  // THREE WAYS IN, because which one the LG keyboard uses is not documented:
  // committed text, text still being composed, and plain key events.
  if (e->type == SDL_TEXTINPUT) {
    visto(1); composto[0] = 0;
    if (ultimaTecla && e->text.text[0] == ultimaTecla && !e->text.text[1] &&
        SDL_GetTicks() - ultimaTeclaEm < 250) { ultimaTecla = 0; return; }
    ultimaTecla = 0;
    anexar(e->text.text);
    return;
  }
  if (e->type == SDL_TEXTEDITING) {
    visto(2);
    snprintf(composto, sizeof composto, "%s", e->edit.text);
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Back on the remote reaches here as AC_BACK (main.c normalises webOS's 482),
  // so Backspace is the keyboard's delete key, never "leave".
  // Back with the TV keyboard up and something typed only puts the keyboard
  // away (the keyboard's own Back may reach us too); Back again cancels.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE) {
    if (SDL_IsTextInputActive() && (texto[0] || composto[0])) { teclado(0); return; }
    fechar(CAMPO_CANCELOU);
    return;
  }
  if (k == SDLK_BACKSPACE || k == SDLK_DELETE) {
    if (composto[0]) composto[strlen(composto) - 1] = 0; else apagarUm();
    return;
  }
  if (k == SDLK_v && (e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) {
    char *clip = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    anexar(clip); SDL_free(clip);
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (e->key.repeat) return;
    // The keyboard's Enter (or OK on Save) saves; OK on the field brings the
    // TV keyboard back if it was dismissed; OK on Cancel cancels.
    if (foco == 2) fechar(CAMPO_CANCELOU);
    else if (foco == 1 || SDL_IsTextInputActive()) fechar(CAMPO_PRONTO);
    else teclado(1);
    return;
  }
  if (k == SDLK_DOWN) { if (foco == 0) { foco = 1; teclado(0); } return; }
  if (k == SDLK_UP)   { if (foco > 0) { foco = 0; teclado(1); } return; }
  if (k == SDLK_LEFT)  { if (foco == 2) foco = 1; return; }
  if (k == SDLK_RIGHT) { if (foco == 1) foco = 2; return; }
  // A keyboard that sends key presses instead of text: printable keys type.
  if (!(e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI | KMOD_ALT)) && k >= 32 && k < 127) {
    char c[2] = { (char)k, 0 };
    if ((e->key.keysym.mod & KMOD_SHIFT) && k >= 'a' && k <= 'z') c[0] = (char)(k - 32);
    if (e->key.keysym.mod & KMOD_SHIFT) {
      const char *de = "-=;',./`[]\\1234567890", *para = "_+:\"<>?~{}|!@#$%^&*()";
      const char *p = strchr(de, c[0]);
      if (p) c[0] = para[p - de];
    }
    visto(3);
    anexar(c);
    ultimaTecla = c[0]; ultimaTeclaEm = SDL_GetTicks();
  }
}

void campo_atualizar(float dt) {
  if (!aberto && anim < 0.002f) { anim = 0.0f; return; }
  anim = ajustes_animacoes_reduzidas() ? (aberto ? 1.0f : 0.0f)
                                       : anim_mola(anim, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
}

static void botao(float x, float y, const char *rot, int sel, float a) {
  int tom = sel ? 20 : 236;
  gfx_cor((GfxRect){ x, y, CP_BTN_W, CP_BTN_H }, 0.5f, 1, 1, 1, (sel ? 1.0f : 0.10f) * a);
  { TxtLinha l = txt_linha(TXT_BODY, i18n(rot), tom, tom, tom, 255);
    txt_desenhar_alpha(l, x + (CP_BTN_W - l.w) * 0.5f, y + (CP_BTN_H - l.h) * 0.5f, a); }
}

void campo_desenhar(Uint32 agora) {
  float a = anim_suave(anim), x, y, cx;
  char mostra[CAMPO_MAX * 3 + 8];
  if (anim < 0.01f) return;
  x = (NV_TELA_W - CP_W) * 0.5f;
  y = (NV_TELA_H - CP_H) * 0.5f + (1.0f - a) * 30.0f;
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0, 0, 0, 0, 0.72f * anim);
  gfx_cor((GfxRect){ x, y, CP_W, CP_H }, 28.0f / CP_H, 0.075f, 0.078f, 0.088f, 0.99f * a);
  { TxtLinha l = txt_linha(TXT_HEADLINE, i18n(titulo), 245, 248, 255, 255);
    txt_desenhar_alpha(l, x + CP_PAD, y + CP_PAD, a); }
  if (dica[0])
    txt_bloco(TXT_CAPTION2, i18n(dica), 160, 164, 175, x + CP_PAD, y + CP_PAD + 52.0f,
              CP_W - CP_PAD * 2.0f, 28.0f, a * 0.9f, 2);
  // The field. A secret shows its start and end only, enough to check it.
  { GfxRect f = { x + CP_PAD, y + 150.0f, CP_W - CP_PAD * 2.0f, CP_CAMPO_H };
    size_t n;
    gfx_cor(f, 14.0f / f.h, 1, 1, 1, (foco == 0 ? 0.14f : 0.06f) * a);
    if (foco == 0) gfx_anel_fora(f, 14.0f / f.h, 2.0f, 2.0f, 0.95f, 0.96f, 0.99f, 0.8f * a);
    snprintf(mostra, sizeof mostra, "%s%s", texto, composto);
    n = strlen(mostra);
    if (secreto && n > 20)
      snprintf(mostra + 10, sizeof mostra - 10, "\xE2\x80\xA6%s", texto + strlen(texto) - 8);
    cx = f.x + 24.0f;
    if (mostra[0]) {
      TxtLinha l = txt_linha_corta(TXT_CALLOUT, mostra, 246, 248, 255, 255, f.w - 48.0f);
      txt_desenhar_alpha(l, cx, f.y + (f.h - l.h) * 0.5f, a);
      cx += l.w;
    } else {
      TxtLinha l = txt_linha(TXT_CALLOUT, i18n("Digite com o teclado da TV"), 120, 124, 134, 255);
      txt_desenhar_alpha(l, cx, f.y + (f.h - l.h) * 0.5f, a);
    }
    if (foco == 0 && ((agora / 500) % 2 == 0 || ajustes_animacoes_reduzidas()))
      gfx_cor((GfxRect){ cx + 3.0f, f.y + 22.0f, 3.0f, f.h - 44.0f }, 0.5f, 0.95f, 0.96f, 0.99f, a);
    { char cont[48];
      snprintf(cont, sizeof cont, "%d / %d", (int)strlen(texto) + (int)strlen(composto), maxN);
      TxtLinha l = txt_linha(TXT_CAPTION2, cont, 140, 144, 155, 255);
      txt_desenhar_alpha(l, f.x + f.w - l.w, f.y + f.h + 10.0f, a); } }
  botao(x + CP_PAD, y + CP_H - CP_PAD - CP_BTN_H, "Salvar", foco == 1, a);
  botao(x + CP_PAD + CP_BTN_W + 20.0f, y + CP_H - CP_PAD - CP_BTN_H, "Cancelar", foco == 2, a);
}
