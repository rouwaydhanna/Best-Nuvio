// RECOMMEND TO A FRIEND — the shared surface for sending and for friends.
//
// WHY IT LEFT ctxmenu.c. The "I pick the friend, I pick the phrase" flow was
// born inside the poster's context menu because it was the only door that
// existed. When the detail screen's circular button asked for the SAME flow,
// the options were two: call ctxmenu from inside detail.c (and the poster menu
// is not the detail menu — it talks about a home index, has "Ver detalhes" (See
// details) and opens by long press), or duplicate the two screens. The third
// way out is this one: the screens became a module, and ctxmenu.c and detail.c
// started opening the SAME modal. There aren't two contact lists, nor two
// "Enviado para X" (Sent to X) notices, nor two ways to go back one step.
//
// WITHOUT A COMPILED URL IT DOESN'T OPEN. recenviar_abrir returns 0 when
// recomenda_ativo() is 0, and whoever draws the button already hides it before
// that — the same rule as everything else in this function.
#ifndef NV_RECENVIAR_H
#define NV_RECENVIAR_H

#include "catalogo.h"
#include <SDL2/SDL.h>

// Opens on "Para quem?" (To whom?) with the title to recommend. The CatItem is
// COPIED: catalogo.c's vector changes block on every republication of the
// discovery, and keeping the pointer for several seconds is exactly the defect
// that brought down salvospainel.c on the TV (see the long note there). 1 when
// it opened.
int  recenviar_abrir(const CatItem *ci);

// Opens straight on the friends screen, with no title to send. It is the door
// of the Social tab and of the empty state: "I have no friends" isn't solved by
// picking a movie first.
int  recenviar_abrir_amigos(void);

int  recenviar_aberto(void);
void recenviar_evento(const SDL_Event *e);
void recenviar_atualizar(float dt, Uint32 agora);
void recenviar_desenhar(Uint32 agora);

#endif
