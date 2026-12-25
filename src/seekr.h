#ifndef NV_SEEKR_H
#define NV_SEEKR_H
#include "gl_compat.h"

// The key and the counter belong to the account logged in on this TV.
int seekr_key_configured(void);
int seekr_key_personal_configured(void);
int seekr_key_integrated(void);
int seekr_set_key(const char *key2); // empty string removes; never expose in UI/log
int seekr_used_today(void);
// What Seekr answered for the last title this session (shown in Settings so a
// rejected key or a title without thumbnails is not a silent nothing).
enum { SEEKR_EST_NOTHING, SEEKR_EST_OK, SEEKR_EST_NO_PREVIEW, SEEKR_EST_REFUSED,
       SEEKR_EST_LIMIT, SEEKR_EST_NET };
int seekr_state(void);

void seekr_prepare(const char *imdb, long tmdb, int season, int episode2);
void seekr_duration(double seconds); // call only with a real pipeline duration
void seekr_prefetch(double seconds); // a thumbnail close to the start position
void seekr_pump(void);            // GL upload, only on the draw thread
int seekr_preview(double seconds, GLuint *tex, double *cueSeconds);
#define SEEKR_PREVIEWS 5
typedef struct {
  GLuint tex;
  double seconds;
  float aspect;
  int valid;
} SeekrPreview;
// The center is the chosen cue; the neighbours follow the VTT order. Ends are
// invalid, without repeating the first/last frame to fill the queue.
int seekr_track(double seconds, SeekrPreview frames[SEEKR_PREVIEWS]);
void seekr_close(void);
// ALL THE PICTURES OF THE FILM, for finding out who is in the scene (scene_cast.c). For a
// worker: a picture may first have to come down with the sheet it is on, and that sheet
// (18 MB once open) stays open for the next one until seekr_reel_rest.
typedef struct SeekrReel SeekrReel;
typedef struct SeekrAsk SeekrAsk;
SeekrReel *seekr_reel(void);                          // of the film that plays; NULL without pictures
SeekrReel *seekr_reel_ask(SeekrAsk *a);               // of another episode: asks Seekr, and frees the question
void   seekr_reel_close(SeekrReel *r);
int    seekr_reel_current(const SeekrReel *r);        // 0 = another film plays by now
unsigned seekr_reel_film(const SeekrReel *r);         // the same number for the same pictures
unsigned seekr_reel_title(const SeekrReel *r);        // seekr_title of what it is of
unsigned seekr_title(const char *imdb, int season, int episode2);
int    seekr_reel_count(const SeekrReel *r);
double seekr_reel_second(const SeekrReel *r, int i);  // of the film
int    seekr_reel_at(const SeekrReel *r, double seconds);   // the picture nearest to a moment
int    seekr_reel_open(const SeekrReel *r, int i);    // 1 = its sheet is open: it costs next to nothing
int    seekr_reel_together(const SeekrReel *r, int i, int j);     // 1 = on one sheet
struct SDL_Surface *seekr_reel_picture(SeekrReel *r, int i);      // R, G, B, A; free it. NULL = no luck
void   seekr_reel_rest(SeekrReel *r);
int seekr_has_pictures(void);
int seekr_may_have_pictures(void);                    // or still waits for Seekr's answer about this title
// PICTURES OF ANOTHER EPISODE than the one that plays (recap_scenes.c). seekr_ask is for
// the draw thread and gives NULL without a key; seekr_ask_pictures is for a worker, takes
// one picture near each moment `at` (0..1 of `dur`) and frees the question. What it finds
// goes to `got` one by one, in the order of the episode; the surface is got's to free.
SeekrAsk *seekr_ask(const char *imdb, long tmdb, int season, int episode2, double dur);
void seekr_ask_drop(SeekrAsk *a);                     // never asked after all
int seekr_ask_pictures(SeekrAsk *a, const double *at, int n,
                       void (*got)(int i, struct SDL_Surface *picture, void *ctx), void *ctx);
// THE FILM'S OWN COLORS (deck.c draws its bar with them), one line for each pixel of the
// bar. A thumbnail gives as many lines as it has room for, from its left side to its
// right, each with the color of its top, middle and bottom there; a worker walks the
// sheets one by one while the film plays, and what it found is kept on this TV for the
// next time.
// Fills `n` moments spread over `dur` seconds; known[i] = 1 where the color is there.
// Returns how many are known. The version changes whenever there are new ones.
#define SEEKR_MOMENTS 1728
unsigned seekr_colors_version(void);
int seekr_colors(double dur, int n, unsigned char (*rgb)[9], unsigned char *known);

// Pure WebVTT reader, used by the test and by the worker. Returns the number of cues.
typedef struct {
  double start, end_pos;
  char url[768];
  int x, y, w, h;
} SeekrCue;
int seekr_read_vtt(const char *vtt, SeekrCue *out2, int max);
int seekr_choose_cue(const SeekrCue *cues, int n, double secondSource);
#endif
