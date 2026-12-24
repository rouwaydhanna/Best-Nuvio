#ifndef NV_SCENE_BOOK_H
#define NV_SCENE_BOOK_H
#include "face_groups.h"
#include "same_scene.h"
// WHAT IS KNOWN OF THE FILM THAT PLAYS, for the names on the pause screen: of each of
// Seekr's pictures its colors and the faces in it. The more pictures it has seen, the more
// people it recognizes, and a name learned in one scene counts in all of them.
// One thread at a time (scene_cast.c's worker). tests/scene_book.c.
typedef struct SceneBook SceneBook;
#define SCENE_BOOK_PICTURES 2200

SceneBook *scene_book_open(int pictures);
void scene_book_close(SceneBook *b);

// Picture i, R, G, B, A per pixel. Its colors take a few milliseconds, its faces half a
// second on the TV; _look returns how many faces it kept.
void scene_book_colors(SceneBook *b, int i, const unsigned char *px, int w, int h, int pitch);
int  scene_book_look(SceneBook *b, int i, const unsigned char *px, int w, int h, int pitch);
int  scene_book_has_colors(const SceneBook *b, int i);
int  scene_book_looked(const SceneBook *b, int i);
int  scene_book_faces(const SceneBook *b);

// Names everybody again with what is known now.
void scene_book_name(SceneBook *b, const FaceKnown *known, int nKnown, int people);
// Who is in the scene that picture `here` is in: the nearest picture first, the largest face
// first. `pictures` (NULL = never mind) is how many it has.
int  scene_book_who(SceneBook *b, int here, int *who, int max, int *pictures);
// What to remember of a person for the next episode (face_groups_look).
int  scene_book_remember(const SceneBook *b, const FaceKnown *known, int nKnown, int people, int p, FaceCode out);
#endif
