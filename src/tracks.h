// AUDIO and SUBTITLE panels opened by the player's respective icons.
// Subtitles groups tracks by language and offers style on a separate page.
//
// In the selector, embedded tracks stay together under "Embutidas" (Embedded); addon subtitles
// are grouped by language, with the preferences before the others.
#ifndef NV_TRACKS_H
#define NV_TRACKS_H
#include <SDL2/SDL.h>

// Resets what belongs to the SESSION and not to the device — today, which external
// subtitle is in effect. Called by the player when a new playback starts.
void tracks_restart(void);
// ANOTHER FILE under the same film (the automatic source gave up on the first one):
// what was decided from the old file's tracks is decided again from the new one's.
void tracks_new_source(void);
// The viewer picks an audio track: from here on the app leaves the audio alone.
void tracks_pick_audio(int i);
// The file that plays has no audio in the wanted language: which language that is, and
// only once per file. NULL while that isn't sure, and when the viewer picked a track.
const char *tracks_audio_missing(Uint32 now);
// CATCH A MISSED LINE (1.8.0): the person went back from `from` to `to` seconds
// with subtitles off. They come on until the film passes `from` again, then go
// off by themselves. A long jump back is not a missed line and does nothing.
void tracks_catch_up(double from, double to);

void tracks_open(void);
// 0 = audio, 1 = legenda.
void tracks_open_em(int col);
int  tracks_is_open(void);

// SUBTITLE STYLE, for the sheet in Settings: the lines of the player's own style page
// that make sense without a film (not the delay nor the sync).
enum { TRACKS_STYLE_SIZE, TRACKS_STYLE_COLOR, TRACKS_STYLE_FONT, TRACKS_STYLE_BOLD,
       TRACKS_STYLE_OUTLINE, TRACKS_STYLE_BG, TRACKS_STYLE_OPACITY, TRACKS_STYLE_POSITION,
       TRACKS_STYLE_RESTORE, TRACKS_STYLE_N };
const char *tracks_style_label(int i);                      // English, for i18n()
void tracks_style_value(int i, char *dst, size_t size);
void tracks_style_adjust(int i, int dir);                   // applies and saves
void tracks_close(void);   // the player is closing
void tracks_event(const SDL_Event *e);
void tracks_update(float dt, Uint32 now);
void tracks_draw(Uint32 now);
// While the embedded extraction warms up, the native pipeline stays visible.
int tracks_subtitle_embedded_in_tv(void);

// SUBTITLE TIMING CARD: CH +/- shift the subtitle on screen during playback
// (see tracks.c). The event hook returns 1 when it used the key.
int  tracks_time_event(const SDL_Event *e);
int  tracks_time_is_open(void);
void tracks_time_draw(Uint32 now);

// SUBTITLES AS A SHORT ROW (deck.c): Off, the tracks inside the file and the best
// add-on subtitle of each language, the wanted languages first. `id` goes to
// tracks_pick; choosing the one already on goes to the next in its language.
typedef struct { int id, on, more; char name_str[96]; char from[64]; } TracksPick;
int  tracks_picks(TracksPick *out, int max);
void tracks_pick(int id);
void tracks_sub_name(char *dst, size_t size);        // the one on now, or "Off"
void tracks_delay(int ms);                           // subtitle timing, and it is remembered
#endif
