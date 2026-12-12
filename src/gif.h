// ANIMATED GIF on the collection covers.
//
// The collections that come from the PACKAGE animate through a numbered JPEG
// sequence (folder->frames + frameDir/001.jpg), played at ~15 fps in home.c.
// The ones that come from the ACCOUNT deliver a GIF, and there the animation
// did not happen: the app sends every file to a decoder that returns ONE
// frame, so the cover became the first still image. That is issue #29.
//
// WHERE IT ANIMATES AND WHERE IT DOES NOT, and why:
//
//   Tizen  — animates, and since 1.4.7 the GIF is decoded HERE, in C: LZW,
//            palette, disposal and reduction to the card size on its own
//            thread (gif_fio_*). The browser decodes no frame at all; the
//            main thread only uploads the rows that changed to the texture.
//            See the "why native" note in gif.c (#84).
//
//   webOS  — does NOT animate, and returns 0. The decoder here compiles and
//            runs on the LG (it is the same C, tested on the Mac), but turning
//            the animation on there is another change, not measured on the
//            device: gif_can_animate stays 0 and the caller draws the still
//            cover, as always.
#ifndef NV_GIF_H
#define NV_GIF_H
#include <stddef.h>
#include "gl_compat.h"

// DOES THIS DEVICE ANIMATE GIF? 0 on webOS and Mac; on Tizen, 1 when the
// budget below is not zero (1 GB TV: 0, the still photo stays). It exists so
// the CALLER pays nothing where the answer is no: without it, the focused
// poster would request the GIF download on every focus, only for gif_texture
// to return 0 in the end — bandwidth and cache space spent on a file that
// will never be drawn.
int gif_can_animate(void);

// ANIMATION BUDGET BY RAM (24/09/2026, 1 GB TV that died on the profile
// screen and on the home). The cost of a GIF is what it decodes per lap:
// frames x logical screen x 4 bytes (gif_cost) — what the decoder composes
// per lap. `memGB` is
// navigator.deviceMemory (0 = the browser did not say). Returns bytes; 0 = does not
// animate; GIF_NO_CEILING = no limit (the previous behavior). The table, and
// where each number came from, is in gif.c. Pure arithmetic: tested on the Mac.
#define GIF_NO_CEILING ((size_t)-1)
size_t gif_budget_to(double memGB);
size_t gif_cost(int frames, int screenW, int screenH);

// Call ONCE PER SCREEN FRAME (main.c). Releases the current animation
// when nobody has requested gif_texture for more than NV_GIF_IDLE_MS: it is
// what ends the decode thread and frees the file and the buffers when the
// profile screen closes or the focus leaves the poster — before this they stayed
// held until the NEXT GIF. Outside Tizen it does nothing.
void gif_idle(void);

// Is the file a GIF with MORE THAN ONE frame? Reads only the block structure,
// which is all prefixed by size — it decodes no pixel.
int gif_animated(const char *path_str);

// ONE FRAME LOCATED IN THE FILE, with no pixel decoded.
//
// `descarte` is the GIF disposal method (a field of the Graphic Control
// Extension), and it decides what remains on screen BEFORE the next frame is
// drawn over it:
//   0/1 = leave as is   2 = clear this frame's area   3 = go back to the previous state
// Without honoring it, partial-frame GIFs (which are most animated GIFs,
// because only the part that changes goes in each frame) turn into
// accumulated dirt.
typedef struct {
  int lag;                 // ms this frame stays on screen
  int discard;               // 0..3, ver acima
  int left, top, larg, alt;   // rectangle of this frame inside the logical screen
  // BYTE ranges in the original file. For the decoder's use; do not interpret.
  size_t gce, gceN, ini, end_pos;
} GifFrame;

// Walks the blocks of a GIF already read into memory and fills up to `max`
// frames. Returns how many it found (0 when it is not a GIF, or when the file
// ends before the first frame closes). Only counts a frame whose sub-block
// chain CLOSED: a truncated file does not become a half frame.
int gif_map(const unsigned char *b, size_t n, GifFrame *q, int max);

// --- DECODER (pure C, no GL or browser) ------------------------------------
//
// A whole GIF in memory becomes a sequence of ALREADY COMPOSED frames (logical
// screen with disposal honored) and REDUCED to outW x outH. Only one
// composed frame exists at a time: memory = logical screen x 4 (x 2 with
// disposal 3) + output x 4, and not frames x screen.
typedef struct GifDec GifDec;

// Output size for a card of `largTarget` px: never larger than the logical
// screen (enlarging is the GPU's job, for free), aspect of the logical screen.
void gif_size_out(int screenW, int screenH, int largTarget, int *outW, int *outH);

// GifDec becomes the OWNER of `b` (coming from malloc) and frees it in
// gif_dec_close — and already frees it when gif_dec_open fails. NULL when it
// is not a GIF of 2+ frames or the screen exceeds GIF_SCREEN_MAX pixels.
#define GIF_SCREEN_MAX (1280 * 1280)
GifDec *gif_dec_open(unsigned char *b, size_t n, int outW, int outH);
int  gif_dec_frames(const GifDec *d);
void gif_dec_screen(const GifDec *d, int *w, int *h);
// Decodes the NEXT frame (back to 0 at the end). Returns its index and the
// output rows that changed, [*y0, *y1) — frame 0 always changes everything.
// Returns -1 only if the GifDec is invalid. Corrupt LZW data does not fail:
// the frame keeps what could be read, as in the browser.
int  gif_dec_next(GifDec *d, int *y0, int *y1);
int  gif_dec_delay(const GifDec *d, int frame_);   // ms
const unsigned char *gif_dec_out(const GifDec *d); // RGBA, outW*outH*4
const unsigned char *gif_dec_composite(const GifDec *d); // RGBA of the logical screen
void gif_dec_close(GifDec *d);

// --- DECODE THREAD ------------------------------------------------------------
//
// The GifDec running on its own pthread, GIF_QUEUE frames ahead. The consumer
// (the main thread) never waits: gif_thread_take returns 0 when the next frame
// is not ready yet. Each frame arrives as a SLICE of whole output rows
// (contiguous in memory: they go up with a single glTexSubImage2D), and the
// slices must be consumed IN ORDER — added onto the previous frame, they
// rebuild the output.
#define GIF_QUEUE 3
typedef struct GifThread GifThread;
typedef struct {
  int frame_, lag;         // index and ms it stays on screen
  int y0, y1;                 // linhas [y0, y1) da saida
  const unsigned char *px;    // (y1 - y0) * outW * 4 bytes, linha y0 primeiro
} GifTrack;
// Owner of `b`, like gif_dec_open. NULL on failure (and `b` has already been freed).
GifThread *gif_thread_open(unsigned char *b, size_t n, int outW, int outH);
void gif_thread_size(const GifThread *f, int *outW, int *outH, int *frames);
int  gif_thread_nominal(const GifThread *f);            // ms of one lap, by the file
int  gif_thread_take(GifThread *f, GifTrack *track);   // 1 = ha faixa; nao bloqueia
void gif_thread_return(GifThread *f);                 // after uploading the slice
// Does not block: the thread finishes by itself and frees everything. `f` is no longer valid.
void gif_thread_close(GifThread *f);
// Measure (bench, log): frames decoded and ms of CPU spent on them.
void gif_thread_measure(const GifThread *f, int *frames, double *ms);

// Texture with the frame the animation is showing RIGHT NOW, or 0 when the
// target does not animate, the file is not an animated GIF, the GIF exceeds
// the budget above (and then returns 0 forever, without rereading the file),
// or the frame has not decoded yet. In all those cases the caller draws the
// still photo.
// The texture is reused between calls: it is always the same, with the
// content swapped. Only one poster animates at a time (the focused one), and
// this function relies on that so as not to keep any frame.
//
// THE CLOCK IS HERE, not the caller's: call it ON EVERY DRAW. With no new
// frame due the call uploads nothing (one comparison and one atomic load);
// with a frame due it uploads only the rows that changed. A caller that
// called every 67 ms pinned the GIF to 15 fps, below the file's own pace.
GLuint gif_texture(const char *path_str, int largTarget);

// Releases whatever is held for the current path. Call when the focus leaves.
void gif_stop(void);

// gif_texture HAS ALREADY GIVEN UP on this path (budget, or the decoder did
// not open)? 1 only for the path pinned right now. It exists so the
// collection poster (#141) can say in the log WHY it does not animate:
// without it "refused" and "the first frame has not decoded yet" are the
// same 0 returned by gif_texture. Outside Tizen, 0.
int gif_refused(const char *path_str);

#endif
