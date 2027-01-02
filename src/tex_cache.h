// Texture cache with decoding OFF the draw thread.
//
// Why a thread: decoding measured on the device costs ~30ms per image. At 60fps
// the whole frame is 16,6ms — decoding inline means losing 2 frames for each
// card that enters the screen. The thread decodes into memory; the draw thread
// only does the GL upload (which needs the context and is cheap).
//
// Policy: LRU with an item ceiling. Without a ceiling, walking the whole
// catalog blows the app's memory — the TV has a tight budget and we have already
// seen the web app at 266MB.
#ifndef NV_TEX_CACHE_H
#define NV_TEX_CACHE_H
#include "gl_compat.h"

int  tex_start(int max_items);

// Folder where images coming from URLs are stored on disk. Without it,
// tex_get with http(s) simply does not load — the app does not break, it just
// stays without art.
void tex_cache_dir(const char *dir);
/* Marks the variant that the decode policy will actually request for this
 * layout width (includes scale/quality and Metahub's small cut). */
void tex_cache_mark_larg(int group2, const char *url, float largLayout,
                           int essential_one, int emUse);
void tex_end(void);

// Returns the texture if it is already ready; otherwise 0 and enqueues the
// decode. Never blocks the draw thread.
GLuint tex_get(const char *path_str);
// Same thing, with a 1920 ceiling: for art that takes up the whole screen (home
// hero, detail backdrop, player art). With the common ceiling of 960 those three
// were decoded at half resolution and scaled up on screen.
GLuint tex_get_hero(const char *path_str);
// Half of that, a quarter of the memory and of the upload: what a big picture starts from
// while the page moves (art_stack.h). tex_get_hero accepts it while it asks for the whole.
// `urgent` = it is wanted now, and goes ahead of the cards.
GLuint tex_get_hero_half(const char *path_str, int urgent);

// Scale between the BUFFER pixel and the layout pixel (1 on the TV, 2 on the
// retina Mac). Set once at startup, together with the text one.
void tex_scale(float e);

// IMAGE QUALITY: 0 low, 1 default, 2 high. Comes from the Settings screen.
//
// Changes the DECODE CEILING of each request — how many source pixels the art
// carries for the same drawing — and the full-screen art ceiling. It applies to
// what comes in from now on; what is already decoded stays as it is.
void tex_quality(int level);
// Shrinks a surface by area average to lw x lh, in ABGR8888. Public for
// tests/reduce.c; the decode uses the same function.
struct SDL_Surface *tex_reduce(struct SDL_Surface *src, int lw, int lh);

// Like tex_get, but saying WHAT WIDTH the art will be drawn at, in layout
// pixels. The decode ceiling comes from there, instead of the single default of
// 640 — which was sized for the largest card art and charged the same price as
// for a 212 poster. See the note in tex_cache.c: it is the difference between
// fitting ~40 textures in the budget and fitting ~230.
//
// Prefer this over tex_get for any list art: it is where the cache blows up.
GLuint tex_get_larg(const char *path_str, float largLayout);
// Delivers the smaller texture that already exists while the bigger one is
// reprocessed.
GLuint tex_get_larg_any(const char *path_str, float largLayout);

// Like tex_get_larg, for art THAT IS ONLY WORTH AN INSTANT: the frame of an
// animated sequence, which the screen shows for 67 ms and swaps. The cache
// evicts it before any poster as soon as it leaves the screen — otherwise
// ninety frames per lap sweep out of the cache the rows the person is still
// going to revisit. See the note in dump(), tex_cache.c.
GLuint tex_get_transient(const char *path_str, float largLayout);

// Path of a URL's local FILE, or NULL while it has not arrived. A path that is
// already local comes back as it came. Never blocks: when the file is not yet
// in the disk cache, it requests the download through the SAME network queue as
// the images and returns NULL — calling again on the next frame is expected.
//
// It exists for the collections' focus GIF (#29): gif_texture() needs the FILE
// to build the blob that the <img> animates, and not a texture. tex_get does
// not fit because it returns ONE decoded frame and no way back.
//
// Returns a pointer to a STATIC buffer: use it before the next call, and only
// from the draw thread.
const char *tex_file(const char *url);

// The FIRST 4 BYTES of what the network delivered for `caminho` (1), or 0 when
// the item does not exist or has not downloaded yet. Requests nothing. It
// exists for the collection poster (#141): to decide whether the COVER is an
// animatable GIF and to say in the log what format a "GIF" arrived in. On Tizen
// only GIF becomes a file; the rest lives in the item's memory and vanishes at
// decode, and this is the only witness left.
int tex_magic(const char *path_str, unsigned char magic[4]);

// Aspect ratio (w/h) of the already-loaded texture; 0 if it is not ready yet.
// Needed for the shader's "cover" — without it the art stretches.
float tex_aspect(const char *path_str);
// Width of the SOURCE IMAGE (the file, before shrinking), 0 if unknown or not
// yet decoded. Used to refuse art that is too small for the place (a 400 px
// episode still stretched in the hero, #85).
int   tex_width_source(const char *path_str);

// HAS THIS ART ALREADY FAILED? 1 when the cache tried and did not succeed (404,
// empty body, a format no reader accepts).
//
// It exists for whoever has A FALLBACK and needs to decide between waiting and
// switching: the episode still does not exist for every series, and the hero has
// to fall back to the title's art instead of staying gray. Without this,
// "still loading" and "will never come" are the same 0 returned by tex_obter_*.
int tex_failed(const char *path_str);

// 1 when the art is a DARK AND ACHROMATIC mark — the black logo case — and so
// must be drawn tinted (GFX_BRAND) instead of with its own colors.
//
// It exists because of the TITLE LOGO. TMDB serves the same mark in a light and
// a dark version and does NOT say which is which: there is no field for that,
// and the web app's own ranking sorts only by language and rating. When the
// dark one comes up, it disappears against the dark backdrop.
//
// THERE ARE TWO CONDITIONS, and the second matters as much as the first: dark
// enough (luminance) AND without a color of its own (chroma). Luminance alone
// would also tint white a dark-red brand logo, which is a deliberate color and
// not the wrong variant — it would trade one defect for another. Both measured
// a single time, on the decode thread, sampling 1/16 of the opaque pixels.
//
// Answers 0 while the texture has not loaded: not tinting is the safe default.
int  tex_brand_dark(const char *path_str);

// Is the logo of A SINGLE TONE (a one-color mark, with nothing inside)? 1 yes, 0
// no (several tones: light tile with the dark mark, colored logo with detail),
// -1 while it has not loaded. Only the single-tone one can be tinted by the
// alpha shape (GFX_BRAND) without becoming a flat block.
#define NV_LOGO_TONE_UNIQUE_DEVIATION 28
int  tex_logo_tone_unique(const char *path_str);

// Stable identifier derived from the path, used only in a session's trace. It
// neither prints nor stores the original URL.
unsigned long tex_hash_public(const char *path_str);

// The art's BACKGROUND COLOR — the border average, when the border is opaque
// (a logo with its own background, like Disney+'s gray square). Returns 1 with
// the color; 2 when the border is transparent (cut-out logo: there is no
// background, whoever draws uses its own tile); 0 while the texture has not
// loaded. For the guide to paint the focused card with the color behind the
// channel's logo.
int  tex_color_bg(const char *path_str, float *r, float *g, float *b);
// Average luminance of the opaque pixels, 0..255; -1 while not loaded. It is
// the same measurement as tex_brand_dark, exposed raw: the guide uses it to
// pick a DARK tile under a light logo (the white Paramount+ vanished on the
// light one).
int  tex_luminance(const char *path_str);

// Call once per frame, on the draw thread: uploads to the GPU what the decode
// thread finished. Returns how many it uploaded.
int tex_pump(int max_by_frame);

// Cache frame telemetry: how many lookups by path and how much they cost.
// findIndex was LINEAR over 192 slots and each list card calls it 2-3 times
// per frame; these numbers say whether that really weighs or not.
// HOW MUCH THE FRAME SPENT UPLOADING PIXELS TO THE GPU, and not just how long
// the pumping took. A single hero art is 1920x1080x4 = 8 MB in one
// glTexImage2D; knowing that `bomb` cost 90 ms without knowing whether it was
// ONE big texture or thirty small ones leads to different fixes. Zeroed per
// frame by whoever measures (main.c).
extern int    tex_upl_n;
extern long   tex_upl_bytes;
extern int    tex_n_search;
extern double tex_ms_search;
void tex_new_frame(void);

// `quentes` is what was drawn in this frame or the previous one — the set the
// screen needs. If it goes past the budget, the cache has no way to stop
// evicting, and the number says so before any hypothesis.
void tex_stats(int *items, int *pending, long *bytes,
                      int *hot, long *bytesHot);
// TEXTURE evictions since the last reset (whoever measures resets), and how
// many of them took art that was on screen. The FPS report's `despejos=` counts
// the TEXT cache, and for a long time it was read as if it were this one.
extern int tex_dumps;
extern int tex_dumps_hot;
// The same, accumulated since startup (nobody resets): for the Settings screen.
extern long tex_dumps_total;
extern long tex_dumps_hot_total;

// The budget decided at startup (see budgetMB in tex_cache.c): MB, the total
// RAM read (0 without /proc), how it was decided (0 = by RAM, 1 = fixed in the
// build, 2 = NUVIO_TEX_MB) and how many slots the cache has.
void tex_budget_info(int *mb, long *memTotal, int *fixed, int *slots);
// Threads that take part in the art path. The diagnostic shows these real
// limits of the build, instead of asking the person to configure threads.
void tex_threads_info(int *used, int *available);
// Ceiling chosen in Settings, in MB, applied live and capped by what the TV's
// RAM supports; 0 goes back to automatic. `fixo` becomes 3 when it is in effect.
void tex_set_budget_mb(int mb);
// The value that "Automatico" means: the profile approved by the diagnostic, or
// the device default with 0. Capped by the RAM ceiling; it does not override
// Settings, NV_TEX_MB_FIXED or NUVIO_TEX_MB.
void tex_set_budget_auto_mb(int mb);
// PROFILE PARAMETERS THAT CHANGE LIVE, without restarting (see tv_profile.h):
// how many art network threads stay active (1..created; the excess waits) and
// the hero decode ceiling (0 = only the quality rule). The hero ceiling applies
// to what is decoded from here on.
void tex_set_threads_net(int n);
int  tex_threads_net(void);
void tex_set_ceiling_hero(int larg);
// Effective (profile and quality together) and the profile's alone (0 = no
// ceiling of its own).
int  tex_ceiling_hero(void);
int  tex_ceiling_hero_profile(void);
// Forgets a READY (or failed) art so it can be requested again from scratch —
// the diagnostic's retest measures the decode with the new profile. In-flight
// art is not touched. Returns 1 if it forgot. Only from the draw thread.
int  tex_forget(const char *path_str);
// The network was gone and is back: what failed meanwhile may be asked for again at once.
void tex_retry_failed(void);
// Occupancy in bytes, one sample per second, from oldest to newest. Returns how
// many it wrote (up to `max`, at most 120).
int  tex_history(long *out2, int max);
long tex_budget_bytes(void);

#endif

// How much the DISK cache takes up. On Tizen the "disk" is MEMFS: this is RAM
// that grows the whole session and does not show up in [mem] or in the textures
// total.
long tex_cache_disk_bytes(void);
