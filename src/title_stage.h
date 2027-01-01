// THE TITLE IN FOCUS, LARGE, BESIDE A WALL OF POSTERS (2.26): its picture, its logo and
// what it is about, in the Library and in the search of Find, as Home, Yours and the rest
// of Find show it above their rows.
//
// The page says every frame which title has the focus (title_stage_step) and where the
// words go (title_stage_draw). The change waits until the focus rests and the picture is
// decoded; picture and words then change together, the old ones fading into the new.
#ifndef NV_TITLE_STAGE_H
#define NV_TITLE_STAGE_H
#include <SDL2/SDL.h>
#include "art_stack.h"
#include "catalog.h"

typedef struct {
  char id[40], name[160], art[512], logo[512];
  char why[200];                // why it is here, in the accent color
  char genre[160], meta[96], synopsis[600];
  int  rating;
  float r, g, b;                // its hue, for one without a picture
} StageSays;
typedef struct {
  StageSays now_;
  struct { StageSays s; float a, nameA; int waited, noLogo; } copy[3];   // 0 = the newest
  int n, has;
  char rest[40];
  Uint32 restSince, drawn;
  ArtStack art;
} TitleStage;

enum { STAGE_LEFT = 2, STAGE_RIGHT = 3 };   // where the picture is: the shade of GFX_HERO_FULL
typedef struct {
  GfxRect picture;
  int   side;
  float x, base, logoH, logoW;  // the logo stands on `base`; the words go down from it
  float w;                      // of the words
  int   lines;                  // of the synopsis
  // What the page adds under it all, at `y`. May be NULL.
  void (*foot)(const char *id, float x, float y, float w, float a);
} StageAt;

// What is said about a title, for whoever shows it large. `ci` NULL = it is not in the
// catalog, and then `meta` is all the page knows. Asks about.c for what is missing.
void title_says(const CatItem *ci, const char *imdb, const char *kind, const char *meta,
                StageSays *out);

void title_stage_step(TitleStage *t, const CatItem *ci, const char *why, Uint32 now);   // NULL = nothing
void title_stage_draw(TitleStage *t, const StageAt *at, Uint32 now);
void title_stage_reset(TitleStage *t);      // the page was left: what comes next does not fade from it
#endif
