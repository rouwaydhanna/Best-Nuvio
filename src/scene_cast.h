#ifndef NV_SCENE_CAST_H
#define NV_SCENE_CAST_H
#include <SDL2/SDL.h>
// WHO IS IN THE SCENE THAT IS PAUSED (Roro, 2026-12-23). The app cannot see the film: LG
// draws it on a plane of its own. Seekr's thumbnails are pictures of the film, one every
// ten seconds, so the faces in the last few are compared with the photos of the cast
// (faces.c), here on the TV. Whoever is not surely recognized is not named.
//
// While the film plays, a worker learns the faces of the cast from their photos, once.
// Pausing makes it look at the pictures: a second or two of work, and the pause screen
// only comes up after five.
#define SCENE_CAST_MAX 6
typedef struct { char name_str[64], role[64], photo[512]; long tmdb; } SceneFace;

// Once per frame from the player. `on`: something plays that can have a cast. `still`:
// paused with nothing open over it. `season` and `episode2` are 0 for a film.
void scene_cast_step(Uint32 now, int on, int still, int idx, int season, int episode2, double pos);
void scene_cast_reset(void);                          // the player closed, or another title
int  scene_cast_found(SceneFace out[SCENE_CAST_MAX]); // of the pause going on; 0 = nobody (yet)
int  scene_cast_drawn_title(int idx);                 // 1 = animation: the faces are not the actors'
#endif
