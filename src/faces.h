#ifndef NV_FACES_H
#define NV_FACES_H
// WHOSE FACE IS THAT: finds the faces in a picture and tells whether two of them are the
// same person's. Two small models do it (YuNet and SFace, see deploy/app/art/faces), on this
// TV; no picture and no face leaves it. All of it is slow: from a thread, one at a time.
#define FACE_NUMBERS 128
typedef struct {
  float x, y, w, h, score;   // in the picture's own pixels
  float at[10];              // right eye, left eye, nose, right and left corner of the mouth
} Face;

void faces_start(const char *dirArt);   // where the models are; reads nothing yet
int  faces_ready(void);                 // 1 once both are open (opens them the first time)

// `px` is R, G, B, A per pixel. `zoom` 2 looks at the picture twice as large, which small
// faces need. Largest first; returns how many.
int  faces_find(const unsigned char *px, int w, int h, int pitch, int zoom, Face *out, int max);
// 1 = seen from the side or from behind, or hardly a face: its numbers would say little, and
// such faces are more like each other than like the person they belong to.
int  faces_turned_away(const Face *f);
// The face as FACE_NUMBERS numbers of length 1. 0 on failure.
int  faces_describe(const unsigned char *px, int w, int h, int pitch, const Face *f, float out[FACE_NUMBERS]);
// The same face as it would look in a preview, FACE_TINY pixels tall: a photo made that
// small is more like a small face than the photo itself is.
#define FACE_TINY 26
int  faces_describe_small(const unsigned char *px, int w, int h, int pitch, const Face *f, float out[FACE_NUMBERS]);
// -1 to 1: how much two faces are the same person's. Who it is, is decided in face_groups.c.
float faces_alike(const float a[FACE_NUMBERS], const float b[FACE_NUMBERS]);
#endif
