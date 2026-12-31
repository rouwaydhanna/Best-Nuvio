// EVERY EPISODE'S RATING AS A GRID OF COLORS, the Ratings tab of a series (Roro,
// 2026-12-31, with a picture of seriesgraph.com: "I like the visuals of this website
// when it comes to displaying the ratings of a tv show"). Seasons are the columns,
// episodes the rows, each season's average stands under it, and the show's poster on
// the left. It replaced a flatter one with a season per row (1.5.108).
//
// One cell has the focus; the arrows move it and OK opens that episode on the page.
// This file draws it and walks in it; detail.c says what is in it.
#ifndef NV_RATING_GRID_H
#define NV_RATING_GRID_H
#include "extras.h"

typedef struct {
  int   n;                                    // seasons
  int   season[EX_TEMP_MAX];                  // their numbers
  int   rows[EX_TEMP_MAX];                    // how far down each one goes
  short ep[EX_TEMP_MAX][EX_EP_MAX];           // number of the episode in that row, 0 = none
  short rating[EX_TEMP_MAX][EX_EP_MAX];       // tenths, 0 = not rated yet
} RatingGrid;

// What stands beside the grid. Texts may be NULL.
typedef struct {
  const char *poster, *title, *years;
  int         rating;       // the show's own, tenths
  const char *source;       // whose ratings these are
  int         warn;         // ... and they are not the ones asked for
  const char *episode;      // name of the episode in focus
} RatingSide;

void  rating_grid_reset(void);                                // another show
void  rating_grid_enter(const RatingGrid *g, int season);     // the focus comes in from above
// One arrow. 1 = it moved inside; 0 = the page may do with it what it wants.
int   rating_grid_move(const RatingGrid *g, int dx, int dy);
void  rating_grid_put(const RatingGrid *g, int season, int row);   // the pointer
int   rating_grid_season(void);                               // column in focus (index)
int   rating_grid_row(void);
void  rating_grid_window(const RatingGrid *g, int *first, int *n);  // columns on screen
float rating_grid_height(const RatingGrid *g);
void  rating_grid_step(const RatingGrid *g, float dt, int inside);
float rating_grid_focus(void);                                // 0..1, how much it has the focus
void  rating_grid_draw(const RatingGrid *g, const RatingSide *side, float x, float y,
                       float a, void (*pointer)(int season, int row));
#endif
