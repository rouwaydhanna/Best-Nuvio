#ifndef NV_SCENE_SHELF_H
#define NV_SCENE_SHELF_H
#include "scene_book.h"
// THE BOOKS OF THE LAST FILMS AND EPISODES, kept on this TV (Roro, 2026-12-25: learn the next
// episode ahead of time). The next episode is often watched the evening after, and a film
// goes on where it was left: what was learned of them must still be there. Numbers only, no
// pictures. One thread at a time (scene_cast.c's worker). tests/scene_shelf.c.
#define SCENE_SHELF 6
// `title` is which film or episode (seekr_title), `film` the number of its pictures
// (seekr_reel_film). `whole`: every picture has been looked at. The oldest makes room.
void scene_shelf_put(unsigned title, unsigned film, int whole, const SceneBook *b);
SceneBook *scene_shelf_get(unsigned film, int pictures);     // NULL = not there. scene_book_close it
int  scene_shelf_whole(unsigned title);                      // 1 = all of it is there
void scene_shelf_forget(void);                               // tests: as after a start
#endif
