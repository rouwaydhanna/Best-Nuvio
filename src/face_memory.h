#ifndef NV_FACE_MEMORY_H
#define NV_FACE_MEMORY_H
#include "faces.h"
#include "face_groups.h"
// WHAT IS REMEMBERED OF THE CAST on this TV, so that the next episode starts with it: the
// numbers of their photos (looking at one photo takes the TV half a second), and what they
// looked like in the last episodes of a show. Numbers only, no pictures, and nothing of
// anybody who is not in the cast. One thread at a time (scene_cast.c's worker).
// tests/face_groups.c.
#define FACE_PHOTOS 5            // of one person
#define FACE_LOOKS  2            // episodes of one show
typedef struct {
  unsigned key;                  // the person
  int n;                         // photos with a face in them
  unsigned char main, more;      // 1 = the photo of the cast list, and the others, are done
  unsigned char tries, stored;
  unsigned again;                // ticks: not before this
  unsigned use;
  FaceCode photo[FACE_PHOTOS], small[FACE_PHOTOS];
} FaceCard;

unsigned face_memory_key(long tmdb, const char *name);
FaceCard *face_memory_card(unsigned key);          // found or fresh; never NULL
int  face_memory_looks(unsigned show, unsigned key, FaceCode out[FACE_LOOKS]);
// A look from the same episode takes the place of the one before.
void face_memory_put_look(unsigned show, unsigned film, unsigned key, const FaceCode v);
void face_memory_save(void);                       // what is new since the last time
void face_memory_forget(void);                     // tests: as after a start
#endif
