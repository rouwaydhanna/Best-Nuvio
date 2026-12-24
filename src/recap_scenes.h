// THE SCENES ON THE "WHERE WERE WE?" CARD (recap.c): a few pictures of one episode, in
// the order of the story.
//
// They are Seekr's thumbnails of that episode when there is a key and Seekr knows it,
// otherwise the stills TMDB has of it. Both come on a thread of their own, and each
// picture shows as soon as it is there. Without either there is nothing: the card does
// not wait for them.
#ifndef NV_RECAP_SCENES_H
#define NV_RECAP_SCENES_H
#include "gl_compat.h"

#define RECAP_SCENES 5
// `upTo` (0..1) is how far into the episode the pictures may go: 1 for one that was
// finished. TMDB does not say what moment a still is from, so it is only asked then.
// `thumb` is the episode's main picture, which the card already shows.
void recap_scenes_request(const char *imdb, long tmdb, int season, int episode, double dur,
                          double upTo, const char *thumb);
void recap_scenes_close(void);
// The texture of scene i, 0 while there is none, and its aspect. Draw thread.
GLuint recap_scenes_picture(int i, float width, float *aspect);
#endif
