#ifndef NV_HOME_H
#define NV_HOME_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "catalog.h"

// Row types present in the modern home of Nuvio 1.0.1 legacy.
typedef enum {
  ROW_CONTINUE,   // 16:9 card with progress bar
  ROW_NORMAL,      // poster retrato 2:3
  ROW_HIGHLIGHT,    // editorial selection: panoramic 16:9 landscape art
  ROW_HIGHLIGHT_SQUARE, // editorial selection: larger art at 4:3
  ROW_TOP10,       // ranking usa poster retrato no legacy
  ROW_COLLECTION,     // awards / collections: intermediate landscape
  ROW_SERVICE,     // catalog by service: compact landscape
  ROW_SOCIAL,      // friends' activity: wide editorial with authorship
  ROW_RET,     // recently interrupted session: compact resume strip
  ROW_CATALOGS    // shortcuts to existing catalogs, not titles
} KindRow;

// The item under focus, with the rectangle it occupies on screen in THIS
// frame. The transition to the detail starts from there: the card doesn't
// "open a new screen", it flies until it becomes the hero — and without the
// real origin rect the animation would have to guess where it came from, which
// is exactly what makes a transition look cheap.
typedef struct {
  // Index IN THE CATALOG of the focused card. It was missing, and that is why the
  // detail always opened item 0: the destination screen had no way of knowing
  // what had been opened.
  int idx_;
  GfxRect rect;
  const char *art_img;
  const char *title_text;
  const char *genre_name;
  const char *meta;
} HomeItem;

int  home_start(const char *dirArt);
int  home_item_focused(HomeItem *out);      // 0 if the focus hasn't been drawn yet
int  home_can_options_title(void);
int  home_at_top(void);                   // 1 when Back has nothing left to undo there
// Poster trailer grown to full screen (CH+ on a playing poster): the overlay
// is drawn last, over the top bar (app.c), and the Home's keys go to it.
int  home_trailer_full(void);
void home_draw_message(Uint32 now);       // YELLOW: poster trailers on/off pill
void home_draw_about(Uint32 now);        // focus on a title that accepts long OK
int  home_n_arts(void);                   // collection of backdrops, used by the detail
// Is there an assembled row? Lets the app know that the catalog ARRIVED after
// startup, and not just that it existed at the time of opening.
int  home_has_rows(void);
const char *home_art(int i);
const char *home_art_hero(void);
int home_hero_resumed(void);  // spotlight's resume title index, -1 = none   // last landscape art the hero drew, "" if none
const char *home_backdrop(int i);   // art of catalog title i
void home_event(const SDL_Event *e);
void home_update(float dt, Uint32 now);
// The profile selection covers the Home; discards a long OK and requests from the previous session.
void home_cancel_interaction(void);
// Trailer on the highlight: `topo` (top) = 1 when the home is what is in front
// (no detail, player, panel, menu or card on top). app.c calls it per frame.
void home_trailer_step(int top, float dt, Uint32 now);
void home_draw(Uint32 now);

// Where the hero's ART was drawn in the last frame. The detail screen uses
// this to be born with the backdrop in the same place — the detail's background
// IS the art of the focused title, and it must not reappear, it must continue.
void home_hero_rect(float *x, float *y, float *w, float *h);
void home_end(void);
// Records the interrupted title for the "Retomar agora" (Resume now) contextual
// strip. The strip only exists while the progress makes sense (neither start
// nor end).
void home_register_ret(int idx_, double posSec, double durSec);
int  home_wants_quit(void);
// Drops the "Resume now" row (poster menu); Continue watching is untouched.
void home_dismiss_ret(void);
int  home_asked_open(void);   // OK pressionado: consome o pedido
int  home_asked_play(void);   // OK on a resume card with "OK on the card" = Resume
int  home_asked_menu(void);    // LEFT on the first column: calls the menu
int home_asked_social(void);
int home_asked_person_social(CatItem *out2);
// OK on a channel row ("Ver tudo" of it, or on a channel card — which then
// receives the id so the guide already opens focused on it). `id` may be NULL.
int  home_asked_guide(char *id, int size);
// OK on the Schedule row's "See all" card: open the Schedule tab.
int  home_asked_schedule(void);
// After home_asked_play: 1 when it is one episode by its number, and not where the title is at.
int  home_asked_episode(int *t, int *e);

#endif
