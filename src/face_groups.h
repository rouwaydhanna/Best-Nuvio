#ifndef NV_FACE_GROUPS_H
#define NV_FACE_GROUPS_H
#include "faces.h"
// WHOSE FACES ARE THESE, FOR A WHOLE EPISODE AT ONCE (Roro, 2026-12-24: "not just missing but
// also sometimes included wrong actors"). One small or turned face says little about who it
// is. So the faces of all the pictures are first put together by likeness, without asking who
// they are: in one episode a person keeps the same age, hair and light. Then each group is
// compared with the photos of the cast as one, and gets a name or none. The more faces it
// has, the less alike they need to be.
//
// Pure: no picture, no thread, no network. tests/face_groups.c.

typedef signed char FaceCode[FACE_NUMBERS];              // the numbers of a face, a byte each
void  face_code(const float v[FACE_NUMBERS], FaceCode out);
float face_codes_alike(const FaceCode a, const FaceCode b);   // as faces_alike

typedef struct {
  FaceCode v;
  short picture;                 // nobody is in one picture twice
  unsigned char tall;            // in pixels
} SeenFace;

// What is known of a person beforehand.
enum { FACE_PHOTO,               // a photo of the cast
       FACE_PHOTO_SMALL,         // the same photo as small as a face in a preview, right after it
       FACE_LOOK };              // a whole group of an earlier episode of the same show
typedef struct { FaceCode v; unsigned char person, kind; } FaceKnown;

#define FACE_GROUPS_SEEN  900    // faces in one film
#define FACE_GROUPS_PEOPLE 40
#define FACE_SMALL         34    // pixels: below this the small photo is asked as well

// Writes for each face who it is, or -1, and in `group` (NULL = never mind) a number that
// faces of the same person share, whoever that is. 0 when there was no memory for it.
int face_groups_name(const SeenFace *seen, int n, const FaceKnown *known, int nKnown, int people, signed char *who, short *group);
// What to remember of person `p` for the next episode: the middle of the named faces, if
// they are many and surely that person's by the photos alone. 0 = nothing worth keeping.
int face_groups_look(const SeenFace *seen, int n, const signed char *who, const FaceKnown *known, int nKnown, int people, int p, FaceCode out);
#endif
