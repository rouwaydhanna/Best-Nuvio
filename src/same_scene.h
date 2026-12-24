#ifndef NV_SAME_SCENE_H
#define NV_SAME_SCENE_H
// WHICH OF SEEKR'S PICTURES ARE THE SAME SCENE (Roro, 2026-12-24: "also sometimes included
// wrong actors that werent in the scene"). They are ten seconds apart, and in half of all
// pauses one of the four around it shows another place. Told apart by their colors: how much
// of the picture has which color, wherever it stands, so another camera angle in the same
// room still fits. Where the colors alone leave it open, a person in the same clothes in both
// pictures decides.
//
// Pure: no picture library, no thread. tests/scene_book.c.
#define SCENE_BINS   10
#define SCENE_COLORS (SCENE_BINS * SCENE_BINS * SCENE_BINS)     // light, red-green, yellow-blue
typedef struct { unsigned char v[SCENE_COLORS]; } SceneColors;

// The colors of a part of a picture, R, G, B, A per pixel. 0 = the part is too small.
int   scene_colors(const unsigned char *px, int w, int h, int pitch, int x0, int y0, int x1, int y1, SceneColors *out);
float scene_colors_alike(const SceneColors *a, const SceneColors *b);        // 0 to 1

// From how much on two pictures are the same place, in this film: pictures far apart are
// other places, and in a film that is blue from beginning to end they are alike too.
float same_scene_limit(const SceneColors *picture, const unsigned char *known, int n);

// Who wears what: `group` is the same for the same person (face_groups.h).
typedef struct { SceneColors clothes; short picture, group; unsigned char dressed; } SceneDress;

#define SCENE_BACK  6            // pictures: a minute before
#define SCENE_AHEAD 3
// Marks in in[0..n-1] the pictures of the scene that picture `here` is in, and returns how
// many. Looks no further than SCENE_BACK and SCENE_AHEAD.
int same_scene(const SceneColors *picture, const unsigned char *known, int n, float limit,
               const SceneDress *dress, int nDress, int here, unsigned char *in);
#endif
