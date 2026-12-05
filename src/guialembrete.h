// THE PROGRAM REMINDER NOTICE, on any screen (home, detail, player, guide).
// The list lives in lembrete.h; here are the clock, the card and its keys.
//
// CARD: "<Program> starts now on <Channel>" with Watch and Dismiss, in the top
// corner, above everything. Disappears on its own after GLEM_CARTAO_MS. While
// it is up, LEFT/RIGHT/OK/Back are its own — the rest pass through.
// ALREADY WATCHING THE CHANNEL (full screen, strip or guide preview): only a
// short notice, with no buttons and not grabbing any key.
//
// CLOCK: glem_passo checks the list at most once per second, without
// allocating anything.
#ifndef NV_GUIALEMBRETE_H
#define NV_GUIALEMBRETE_H
#include <SDL2/SDL.h>

#define GLEM_CARTAO_MS 15000u
#define GLEM_CURTO_MS   4500u

void glem_passo(float dt, Uint32 agora);
int  glem_evento(const SDL_Event *e);   // 1 = consumiu
void glem_desenhar(Uint32 agora);
int  glem_cartao_aberto(void);
// Short one-line notice (setting/cancelling a reminder in the guide uses this).
void glem_aviso_curto(const char *texto);
// "Assistir" (Watch) on the card: the app consumes it and plays the channel
// (id in `id`).
int  glem_pediu_assistir(char *id, size_t tam, char *nome, size_t tamNome,
                         char *base, size_t tamBase);
// For the capture (tests/guia_shot): builds the card as if the reminder came due.
void glem_teste_cartao(const char *titulo, const char *canal, int curto);

#endif
