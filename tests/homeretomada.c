// SPOTLIGHT DOWN AND THE "RESUME NOW" MENU (Roro, 2026-12-07).
//
//   1. Down from the spotlight lands on the card of the SAME title in the row
//      below (Continue watching), not on the card last focused there.
//   2. The poster menu opened on the "Resume now" card offers "Start from
//      beginning" and "Dismiss from Resume now". Start asks for playback from
//      zero; Dismiss drops only that row: the title keeps its progress and its
//      Continue watching card.
//
// No window or network: includes src/home.c (its focus state is static) and
// links the rest of the app, like tests/hold.sh.
#include "../src/home.c"
#include "ctxmenu.h"
#include <assert.h>

static Uint32 relogio = 1000;
static void quadro(void) { relogio += 16; home_atualizar(0.016f, relogio); }
static void tecla(void (*f)(const SDL_Event *), int tipo, int k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = tipo; e.key.keysym.sym = k;
  f(&e);
}
static const Fileira *naHome(const char *chave) {
  for (int r = 0; r < nFileiras; r++) if (!strcmp(fileiras[r].chave, chave)) return &fileiras[r];
  return NULL;
}

int main(void) {
  static CatItem it[5];
  static CatFileira fs[2];
  const Fileira *cw;
  int i;
  fil_definir_limite(FIL_LIMITE_MAX);
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true}");
  for (i = 0; i < 5; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%07d", 100 + i);
    snprintf(it[i].titulo, sizeof it[i].titulo, "T%d", i);
    snprintf(it[i].tipo, sizeof it[i].tipo, "movie");
    it[i].progresso = i < 4 ? 40 : 0;
  }
  snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching");
  snprintf(fs[0].titulo, sizeof fs[0].titulo, "Continuar assistindo");
  fs[0].ini = 0; fs[0].n = 4;
  snprintf(fs[1].chave, sizeof fs[1].chave, "lista");
  snprintf(fs[1].titulo, sizeof fs[1].titulo, "Lista");
  snprintf(fs[1].base, sizeof fs[1].base, "https://addon.invalid");
  snprintf(fs[1].catId, sizeof fs[1].catId, "top");
  fs[1].ini = 4; fs[1].n = 1;
  cat_definir_tudo(it, 5, fs, 2);
  quadro(); quadro();
  cw = naHome("continue_watching");
  assert(cw && fileiras[0].chave == cw->chave);

  // 1. Last focus in the row was card 0; the spotlight shows card 3.
  focoHero = 1;
  foco.colunaLembrada[0] = 0;
  heroAtual = 3;
  tecla(home_evento, SDL_KEYDOWN, SDLK_DOWN);
  if (focoHero || foco.fileira != 0 || foco.coluna != 3) {
    fprintf(stderr, "Down do destaque foi para fileira %d coluna %d (esperado 0/3)\n",
            foco.fileira, foco.coluna);
    return 1;
  }
  puts("ok  descer do destaque foca o mesmo titulo em Continuar assistindo");
  // A title that is not in the row: the remembered column, as before.
  tecla(home_evento, SDL_KEYDOWN, SDLK_UP);
  assert(focoHero);
  foco.colunaLembrada[0] = 1;
  heroAtual = 4;
  tecla(home_evento, SDL_KEYDOWN, SDLK_DOWN);
  assert(!focoHero && foco.fileira == 0 && foco.coluna == 1);
  puts("ok  titulo fora da fileira: coluna lembrada");

  // 2. A session that stopped midway: the "Resume now" row on top.
  home_registrar_retorno(2, 600.0, 3000.0);
  quadro();
  assert(naHome("last_session") && fileiras[0].tipo == FILEIRA_RETORNO);
  ctx_marcar_retomada();
  ctx_abrir(2);
  assert(ctx_aberto());
  tecla(ctx_evento, SDL_KEYUP, SDLK_RETURN);     // the OK that opened it
  tecla(ctx_evento, SDL_KEYDOWN, SDLK_RETURN);   // 1st option: Start from beginning
  assert(!ctx_aberto() && ctx_pediu_do_inicio() == 2 && ctx_pediu_do_inicio() == -1);
  puts("ok  menu da retomada: Comecar do inicio pede o titulo");

  ctx_marcar_retomada();
  ctx_abrir(2);
  tecla(ctx_evento, SDL_KEYUP, SDLK_RETURN);
  tecla(ctx_evento, SDL_KEYDOWN, SDLK_DOWN);
  tecla(ctx_evento, SDL_KEYDOWN, SDLK_RETURN);   // 2nd: Dismiss from Resume now
  assert(!ctx_aberto());
  quadro();
  assert(!naHome("last_session"));
  cw = naHome("continue_watching");
  assert(cw && cw->n == 4 && cat_item(2)->progresso == 40);
  puts("ok  dispensar tira so a Retomar agora; Continuar assistindo fica igual");

  // An ordinary card's menu does not carry the two rows.
  ctx_abrir(0);
  tecla(ctx_evento, SDL_KEYUP, SDLK_RETURN);
  tecla(ctx_evento, SDL_KEYDOWN, SDLK_RETURN);   // 1st option is "Ver detalhes" again
  assert(ctx_pediu_detalhes() == 0 && ctx_pediu_do_inicio() == -1);
  puts("ok  card comum: menu de sempre");
  puts("homeretomada: tudo ok");
  return 0;
}
