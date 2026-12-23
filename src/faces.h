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
// The face as FACE_NUMBERS numbers of length 1. 0 on failure.
int  faces_describe(const unsigned char *px, int w, int h, int pitch, const Face *f, float out[FACE_NUMBERS]);
// -1 to 1: how much two faces are the same person's. SFace's makers say from 0.363; the
// app asks for more (scene_cast.c).
float faces_alike(const float a[FACE_NUMBERS], const float b[FACE_NUMBERS]);

// WHO IS THERE. `score` has `people` numbers for each of `faces` faces, how much that face
// is like each person; `picture[f]` says which picture face f is in (0 = the nearest).
// Writes who was surely recognized, the nearest picture first, and returns how many.
#define FACES_PEOPLE 32
#define FACES_SEEN   48
int faces_decide(const float *score, const int *picture, int faces, int people, int *who, int max);
#endif
