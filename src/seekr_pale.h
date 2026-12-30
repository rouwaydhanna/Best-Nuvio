// PREVIEW PICTURES WITHOUT COLOR. Seekr's thumbnails come ready-made. Those of some films
// seem to be cut from an HDR copy and saved as they were: HDR's numbers read as ordinary ones
// give a gray, flat picture. Roro saw it on Dune: Part Two (2026-12-30): they "lack color and
// does not look like whats on the scene". That this is why is a guess, no such sheet has been
// at hand: the log says what was found ("[seekr] the pictures ...").
//
// It shows over a whole film: nothing in it is near white, not even the credits (HDR keeps
// those numbers for light no TV gives), and the colors are weak. A dark film in ordinary
// color still has a logo, a title or its credits in white.
//
// Pure: no SDL, no lock. Pictures are R, G, B, A.
#ifndef NV_SEEKR_PALE_H
#define NV_SEEKR_PALE_H
typedef struct { unsigned long lit, white; double color; } PaleCount;
void pale_count(PaleCount *c, const unsigned char *px, int w, int h, int pitch);
int  pale_is(const PaleCount *c);
void pale_fix(unsigned char *px, int w, int h, int pitch);
void pale_fix_color(unsigned char rgb[3]);
#endif
