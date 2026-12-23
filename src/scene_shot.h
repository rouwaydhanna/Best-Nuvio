// A PICTURE OF THE PAUSED FILM, and whether this TV gives one (Roro, 2026-12-23: who is
// in the scene that is paused?). Recognizing the faces needs the picture first, and LG
// draws the film on a plane the app cannot read. The TV's own screenshot call is the way
// in, asked for by the local service (plugin-service/src/scene-shot.js).
//
// THIS IS THE TEST OF THAT, not the feature: a second after pausing it asks once per
// title and shows what came back, with the picture. It goes quiet by itself after a few
// answers (SCENE_CARDS).
#ifndef NV_SCENE_SHOT_H
#define NV_SCENE_SHOT_H
#include <SDL2/SDL.h>

// Once per frame with the player open. `still`: paused on the film, nothing over it.
void scene_shot_step(Uint32 now, int still);
void scene_shot_reset(void);      // another title, or the player closed
int  scene_shot_is_open(void);    // asking, or its card is up: the pause screen waits
void scene_shot_draw(float a);

// How much of the film there is in a picture of the screen: 1 = there, 0 = black. Looks
// only where the player's controls are not. Pixels are RGBA, `pitch` bytes per line.
int  scene_shot_has_film(const unsigned char *px, int w, int h, int pitch);
#endif
