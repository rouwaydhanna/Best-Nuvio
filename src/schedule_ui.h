// AGENDA screen: the TIMELINE of the series the owner follows.
//
// One column, one vertical axis, one station per series, ordered by the date of
// the next episode. The D-pad only goes up and down; OK turns that series'
// reminder on or off. There is deliberately no second level of navigation: the screen answers
// a single question ("what is coming out, and when"), and opening the title from here is what the
// Library already does.
//
// The data comes whole from schedule.c — this screen knows nothing about the network, TMDB or
// files. It asks for schedule_build() on opening and draws whatever comes back.
#ifndef NV_SCHEDULE_UI_H
#define NV_SCHEDULE_UI_H
#include <SDL2/SDL.h>
#include "gfx.h"
#include "text.h"

int  schedule_ui_start(void);
void schedule_ui_event(const SDL_Event *e);
void schedule_ui_update(float dt, Uint32 now);
void schedule_ui_draw(Uint32 now);
int  schedule_ui_wants_quit(void);   // 1 when Back should close the screen
// Right after schedule_ui_start: 0 = Up next, 1 = Watch history (yours.c).
void schedule_ui_open_tab(int t);
// IMDb id of the title that the context menu (hold OK) asked to open, or
// NULL. Consumed once — the same contract as notices_asked_open.
const char *schedule_ui_asked_open(void);
// "movie" or "tv": the kind of the id above, for a "tmdb:<n>" id that the
// catalog does not know (a watched title Trakt has no IMDb id for).
const char *schedule_ui_asked_kind(void);
int  schedule_ui_menu_is_open(void);

// THE ALARM CLOCK, drawn on any screen that talks about a reminder (the agenda
// station, the hero button, the opening card). It lives here because the three
// need the SAME drawing: three copies diverge, and the divergence shows up
// as "the bell on screen X is a different one".
//
// The owner's request: "the reminder one also has to be one of those alarm clocks
// and it has to be animated, so it is not like the other buttons". The icon is a
// PNG in deploy/app/art/icones (art/icones/lembrete.svg versioned alongside,
// same stroke as its neighbours — there is no SVG renderer in this app); what
// animates is its POSITION and the sound waves beside it, drawn with the
// gfx primitives.
//
// THE DRAWING WAS REDONE after "it is too heavy, I want minimalist and
// elegant": the filled-circle bells became the two slanted strokes at the
// top and the glyph went back to the scale of the row. The why, with the measurements
// that led to it, is in lembrete.svg and in detail.c — here all that matters is that it
// is the SAME file on the three screens, so nobody has to check three times.
//
// `ligado` = the reminder is set. The COLOUR comes through cr/cg/cb, and no longer through
// a single luminance: since the on state is GREEN (owner's request,
// "when it is active it should be a nice little green"), a single channel cannot
// express it. Use schedule_ui_color_reminder so the green is not scattered through the code.
// `desde` is the SDL_GetTicks at which the owner turned it on — 0 when unknown; it serves
// the strong shake at the moment of the switch, which is the only moment when they are
// looking at it.
//
// With "reduce animations" on it neither shakes nor pulses, and the state stays
// legible: the waves stay still and opaque. See settings_animations_reduced.
void schedule_ui_alarm(GfxRect r, int on, float cr, float cg, float cb,
                          float a, Uint32 now, Uint32 since);

// THE ALARM CLOCK COLOUR, in one place.
//
// The green is the EMERALD #66bb6a already in the accent palette (settings.c:204),
// not a new green — the same argument the Social badge already records in
// saved_panel.c. On a LIGHT SURFACE (the focused button, the focused station) it
// will not do: #66bb6a against #f5f5f5 gives 2.2:1, below the 3:1 that AA asks even
// for large symbols. There the SAME green, darkened, is used; it gives 8:1 and is still
// green — darkening does not change the hue, and the hue is what the owner asked for.
//
// COLOUR IS NEVER THE ONLY SIGNAL: the alarm clock when on also gets the sound
// waves and the shake, and when off it has neither. Anyone who cannot tell
// green from grey still reads the state by SHAPE. On a TV at three metres this
// is not theory: it is the difference between seeing the state and guessing.
void schedule_ui_color_reminder(int on, int aboutLight,
                           float *r, float *g, float *b);

// THE EPISODE SYNOPSIS IN UP TO `maxLines` lines, ending in an ellipsis when it
// did not fit. It lives here because the two screens that show an episode synopsis are
// this one and the reminder card, and they have to cut the same way. Returns how many
// lines were drawn (0 when there is no text).
//
// Why not txt_block: it cuts DEAD at the line count, with no ellipsis
// (text.c is maintained by another agent and changing the primitive is not this job). At five lines — the
// title screen's use — nobody notices. At TWO
// the sentence ends mid-way ("...precisa decidir se o") and reads as a drawing
// defect, not as a summary. Here the full lines are filled word by
// word with the same measure as txt_line, and what is left goes to
// txt_line_cut, which already knows how to close with "…".
//
// `maxLines` IS A PARAMETER since the Agenda started drawing the synopsis in a narrow
// column to the right of the row: there, three 30px lines fit within the height of the
// row itself, while the reminder card stays with two.
// Fixing two here would force the Agenda to cut the sentence at the wrong comma.
int schedule_ui_synopsis(TxtStyle style, const char *s, float x, float y,
                     float larg, float leading, int maxLines,
                     int r, int g, int b, float alpha);

// HOW MANY LINES the call above will draw, without drawing anything. It exists because
// the Agenda's right-hand block is CENTRED on the row height, and centring requires
// knowing the height beforehand. Pass the SAME colour you will draw with: the width does not
// depend on it, but the txt_line cache is indexed by colour and measuring in another colour
// rasterises a second copy of each line.
int schedule_ui_synopsis_lines(TxtStyle style, const char *s, float larg,
                            int maxLines, int r, int g, int b);

#endif
