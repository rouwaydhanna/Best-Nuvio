// What live_tv.c (state, keys, tuning) and live_view.c (drawing) share. Nobody else.
#ifndef NV_LIVE_TV_INT_H
#define NV_LIVE_TV_INT_H
#include "live_tv.h"
#include "live_store.h"
#include "live_guide.h"
#include "gfx.h"

enum { LV_WATCH, LV_ROW, LV_LIST, LV_GUIDE };
enum { Z_ROW, Z_NAMES };                    // row and guide: the channels, or the groups' names
enum { LZ_CHANNELS, LZ_GROUPS, LZ_LETTERS };
enum { GK_FAV, GK_REC, GK_NOW, GK_LIST, GK_ALL, GK_HID };
typedef struct { char id[80]; const char *name; int kind, arg; } LvGroup;

enum { TN_OFF, TN_REST, TN_ASK, TN_OPENS, TN_ON, TN_DEAD, TN_WAITS };   // WAITS: "OK starts it"

enum { LM_START, LM_FAV, LM_MOVE, LM_SUBS, LM_SLEEP, LM_OTHER, LM_HIDE, LM_N };

typedef struct {
  const LiveList *l;
  unsigned serial, guideSerial;
  LvGroup *g; int nG;
  int *order, *at, nOrder;                  // the channels that are not hidden, group after group; where each list group begins
  int mode, came, guideFrom;
  int z, gi, ni, fi;                        // the group, the name under the cursor, the channel in it
  int lz, lg, lgf; char q[32]; int searching, kx;
  time_t gt; time_t ws;                     // guide: the moment looked at, and the left edge
  int now, prev;                            // channels, -1
  struct { int on, chan, from, i, n, row[LM_N]; GfxRect box; } menu;
  struct { int on, chan; LiveKey was[64]; int nWas; } mv;
  char digits[5];
  struct { int state, chan, shut; } tune;    // shut: it turned us away (1), and through NordVPN too (2)
  Uint32 banAt;
  // Movement: everything on screen comes out of these.
  float kPage, kRow, kList, kGuide, kBan, kMenu, kNum, kWords;
  float strip, stripV; int stripTo, slot[8], vidAt; float seen;
  float grow; GfxRect growBox; int growing;      // a card that grows out of the cell it was chosen in
  float rowX, rowXV, rowF, rowFV, rowIn;
  float lsY, lsYV, lsF, lsFV, lsIn, gsY, gsYV, gsF, gsFV, keysK, zoneK;
  float gdY, gdYV, gdX, gdXV, fx, fxV, fy, fyV, fw, fwV, gdIn;
  float nmF, nmFV, nmW, nmWV, namesK, menuF, menuFV, upK;
  int still;                                     // the next frame takes its places without moving there
  Uint32 now_;
} Lv;
extern Lv L;

const int *lv_members(int g, int *n);            // the channels of a group
const int *lv_shown(int *n);                     // of what is on the screen: the group, or what was found
int   lv_focus(void);                            // the channel under the cursor, -1
int   lv_line(int *out, int max);                // the groups over the row
int   lv_is_now(int g);                          // that group is about programs, not channels
int   lv_favorite(int chan);                     // its place, -1
int   lv_pinned(int g);
int   lv_all(void);                              // where "All channels" is in L.g; after it only the hidden ones, if there are any
int   lv_first_list(void);                       // where the countries begin in L.g
int   lv_reminded(int chan, time_t start);
int   lv_searched_all(void);                     // the search went through everything
const LiveProg *lv_prog(int chan, time_t t);     // NULL: nobody says
const LiveProg *lv_prog_after(int chan, time_t t);
const LiveProg *lv_guide_prog(int chan);         // the one under the cursor; NULL = the whole line
const char *lv_name(int chan);
const float *lv_color(int chan);                 // the channel's own, sRGB
int   lv_color_now(void);                        // whose color the page takes
void  lv_clock(time_t t, char d[8]);
const char *lv_menu_word(int row, char *value, unsigned size);
int   lv_numbers(void);
float lv_slow(void);                        // 0..1: the channel takes its time
extern const char *const LV_KEYS[38];

// Sizes both need: the keys say which cell a card grows out of.
#define LV_X        96.0f
#define LV_ROW_Y   836.0f
#define LV_CARD_W  376.0f
#define LV_CARD_H  168.0f
#define LV_STEP    396.0f
#define LV_LIST_X  504.0f
#define LV_LINE     96.0f
#define LV_LIST_TOP 140.0f
#define LV_GRP_H    68.0f
#define LV_HOUR_X  372.0f
#define LV_GUIDE_Y 470.0f
#define LV_GUIDE_H 100.0f
#define LV_MIN      10.0f                        // pixels a minute
float lv_group_y(int i);                         // in the long list's left column; -1 = Search
float lv_corner(GfxRect *r, float *whole, float *focus);   // how open it is; whole = the page closing over the picture
GfxRect lv_cell(void);                           // what the cursor is on, now
#endif
