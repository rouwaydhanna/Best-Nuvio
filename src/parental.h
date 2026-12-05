// Parental guide of the title being played — the panel the web app shows in the
// top left corner of the player when the controls appear
// (.player-parental-guide). Up to five "Category · Severity" lines with
// a vertical bar in the highlight color on the left.
//
// The port used to draw something else there: a rating badge with the title's GENRE
// beside it, which doesn't exist on the web. Genre is not a content warning.
#ifndef NV_PARENTAL_H
#define NV_PARENTAL_H

#define PG_MAX 5

// Requests the guide for `imdb` (format "tt1234567"). Doesn't block: fires a thread and
// returns immediately. Calling again with the SAME id doesn't redo the request.
void parental_pedir(const char *imdb);

// How many lines have already arrived (0 while fetching, or when the title has no
// data). `rotulo` is the translated category, `gravidade` the level.
int  parental_n(void);
const char *parental_rotulo(int i);
const char *parental_gravidade(int i);

#endif
