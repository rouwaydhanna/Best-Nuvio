// STREAM AVAILABILITY ON HOME CARDS (Roro, 2026-12-06): "show before even
// clicking on a poster that it's available to watch, and in which resolution,
// through my addons ... most important is to know early if it's out on any
// streaming platform or not."
//
// When a Home card RESTS under the focus (DISP_ESPERA_MS), its id is asked of
// every source addon once, in the background, with the same reentrant query
// the channel prefetch uses (addons_consultar). The answer is boiled down to a
// few facts (best resolution, Dolby Vision / HDR, the streaming service the
// WEB release came from, "only cinema rips") and cached by id, so the badge
// stays on that card while the app is open and the addons are asked again only
// when the entry expires. Nothing is fetched for cards that are only scrolled
// past, and a real source search (opening a title, Play) always wins: the
// lookup in progress is dropped (disp_ceder).
#ifndef NV_DISPONIVEL_H
#define NV_DISPONIVEL_H
#include <SDL2/SDL.h>
#include "catalogo.h"

#define DISP_ESPERA_MS 350u

enum { DISP_NADA = 0, DISP_BUSCANDO, DISP_TEM, DISP_SEM, DISP_SO_CAM };

typedef struct {
  int estado;      // DISP_*
  int altura;      // best resolution among the real (non-cam) sources
  int dv, hdr;     // some real source has Dolby Vision / HDR
  int fontes;      // how many real sources
  char servico[16];// streaming service of a WEB release ("Netflix"), or ""
} DispInfo;

// The id asked of the addons for a card: "tt123" for a movie, "tt123:S:E" for
// a series (the card's own episode, e.g. the Continue watching "next episode",
// else S1E1 = "is the show out at all"). "" for cards that are not movie/series.
void disp_id(const CatItem *ci, char *dst, size_t n);

// Called every frame with the focused Home card. Once the focus has rested
// DISP_ESPERA_MS on it, the card becomes the top candidate and this returns 1:
// the Home then offers the neighbours too (disp_candidato).
int  disp_foco(const CatItem *ci, Uint32 agora);

// PRELOADING. The Home offers cards every frame with a priority (0 = the
// focused card, then its right/left neighbours, then the visible Continue
// watching cards); disp_passo, once per frame, starts the best ones that have
// no fresh answer, at most DISP_TRABALHOS at a time, and only while the focus
// rests and no real source search runs. Answers are kept on disk
// (disponivel.txt), so after a restart the badges are there at once.
void disp_candidato(const CatItem *ci, int prio);
void disp_passo(Uint32 agora);

// What is known about this card now (no network). Returns info.estado.
int  disp_info(const CatItem *ci, DispInfo *out);

// Draws the badges at the card's top-left corner. `foco` 0..1: the focused card
// also shows DV/HDR and the service; the others only the resolution pill.
void disp_desenhar(const CatItem *ci, float x, float y, float maxW, float foco, Uint32 agora);

// A real source search is going to the network: drop the lookup in progress.
void disp_ceder(void);

// Pure, for the test: 1 when the source text says it is a cinema rip
// (CAM, HDCAM, TS, TELESYNC, TC, TELECINE).
int  disp_texto_cam(const char *texto);
#endif
