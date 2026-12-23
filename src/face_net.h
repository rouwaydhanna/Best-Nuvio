#ifndef NV_FACE_NET_H
#define NV_FACE_NET_H
// RUNS A SMALL NEURAL NETWORK, on the processor and with nothing but C. It knows the seven
// kinds of layer that the two face models of faces.c are made of, and reads the files that
// tools/faces/make-model.py writes. The TV has no library for this that an app may use.
typedef struct FaceNet FaceNet;

// The file is mapped, not read: its pages are the system's to take back. NULL when it is
// missing or not one of ours.
FaceNet *face_net_open(const char *file);
void face_net_close(FaceNet *n);

// One result: `c` planes of w x h numbers. Free `v` with free().
typedef struct { int c, w, h; float *v; } FacePlanes;
// `in` holds `c` planes of w x h. Fills `out` in the file's order and returns how many
// there are, 0 on failure. Several seconds of a phone's work at worst: from a thread.
int face_net_run(const FaceNet *n, const float *in, int c, int w, int h, FacePlanes *out, int max);
#endif
