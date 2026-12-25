#ifndef NV_SCENE_CAST_H
#define NV_SCENE_CAST_H
#include <SDL2/SDL.h>
// WHO IS IN THE SCENE THAT IS PAUSED (Roro, 2026-12-23). The app cannot see the film: LG
// draws it on a plane of its own. Seekr's thumbnails are pictures of the film, one every
// ten seconds, so the faces in them are compared with the photos of the cast (faces.c),
// here on the TV. Whoever is not surely recognized is not named, and neither is anybody
// from another scene.
//
// The photos are looked at while the film still loads. While it plays, a worker goes through
// the pictures at its ease, the ones around the place that plays first, and the whole of an
// episode within a few minutes: a person seen well once is then known everywhere
// (scene_book.c). By the time somebody pauses, the names are usually there. What it learned
// of the people is kept for the next episode (face_memory.c), and so is what it learned of
// the pictures of the last few films and episodes (scene_shelf.c). With this episode done it
// goes on with the next one.
#define SCENE_CAST_MAX 12
typedef struct { char name_str[64], role[64], photo[512]; long tmdb; } SceneFace;

// Once per frame from the player. `on`: something that can have a cast plays, or is on its
// way. `still`: paused with nothing open over it. `asked`: the names are wanted while it plays
// too (the controls are up). `season` and `episode2` are 0 for a film.
void scene_cast_step(Uint32 now, int on, int still, int asked, int idx, int season, int episode2, double pos);
// The episode that comes after this one, or 0: its faces are learned while this one plays, so
// that the names are there from its first minute. `dur` is how long an episode is. Told
// before scene_cast_step, every time.
void scene_cast_next(int season, int episode2, double dur);
void scene_cast_reset(void);                          // the player closed, or another title
// Who is in the scene that is paused, or that plays with the controls up. 0 = nobody (yet).
// While it stands still more may follow; whoever was there keeps the place.
int  scene_cast_found(SceneFace out[SCENE_CAST_MAX]);
int  scene_cast_drawn_title(int idx);                 // 1 = animation: the faces are not the actors'
#endif
