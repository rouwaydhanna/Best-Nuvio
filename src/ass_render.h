#ifndef NV_ASS_RENDER_H
#define NV_ASS_RENDER_H

#include <stddef.h>

/* ASS subtitles aren't text for the UI renderer. They're a small scene:
 * each event can have several layers, drawing, fonts, motion and clock effects.
 * This interface lets the player consume only RGBA images and keeps the library
 * choice (libass on ARM/WASM, cue parser fallback) out of the playback screen. */

/* Loads a full ASS document. The body must stay in UTF-8 and is limited to 4
 * MB; the module makes its own copy. */
int  ass_render_load(const char *body_text, size_t size2, unsigned gen);
/* Installs a new full window of the same selection before presentation. */
int  ass_render_update(const char *body_text, size_t size2, unsigned gen);
void ass_render_clear(void);
void ass_render_clear_sources(void);

/* Fonts extracted from Matroska attachments. The name is only informative for
 * libass; the bytes are copied before returning. */
int  ass_render_add_source(const char *name_str, const void *data, size_t size2);

/* Overrides only the glyph color when the person changed the color in the
 * player. Keeps the outline/shadow bitmaps and karaoke timings produced by
 * libass. enabled=0 keeps all the ASS file's colors. */
void ass_render_set_color(int enabled, int r, int g, int b);
// Applies the sheet's typography, color, background and position to ASS
// dialogue. Signs and positioned effects keep the file's composition.
void ass_render_set_style(int bold_on, int shadow, int colorRgb,
                              int bg, int pos2);

/* Area where the video appears on screen (x,y,w,h, possibly beyond the screen
 * in zoom modes), decoded frame size and file font scale (1.0 = as the author
 * made it). Cheap: only applies when it changes. */
void ass_render_set_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double scaleSource);

/* Runs on the graphics thread the pending texture cleanup after a track switch
 * or seek, even when the new track isn't ASS. */
void ass_render_apply_invalidation(void);

/* Generates the quads for the current instant in the player's GL context.
 * Returns the number of libass images drawn, including zero when the track is
 * loaded but there's no live event at this instant. */
int  ass_render_draw(double posSec, int delayMs, float alpha,
                        float x, float y, float w, float h);

/* 1 when libass accepted the current document. Without the library compiled in,
 * returns 0 and subtitle.c remains the reduced SRT/VTT/ASS fallback. */
int  ass_render_active(void);
/* Test/diagnostics: renders the instant on the caller's thread, without GL.
 * Returns the number of images, or -1 with no track/no libass. */
int  ass_render_frame_cpu(double posSec);
const char *ass_render_diagnostics(void);

/* Each track switch/seek invalidates old results before the next presentation. */
void ass_render_gen(unsigned gen);

/* Starts libass on a separate thread, if not started yet. On the C9 startup
 * reads the system font folder and costs ~2.1 s; done when the track is chosen,
 * it runs in parallel with the MKV index instead of delaying the first line. */
void ass_render_prewarm(void);

/* TrueType/OpenType/collection font signature in the first bytes. */
int  ass_render_bytes_are_source(const void *data, size_t n);
/* Reads the font files in `dir` (only those with a font signature; the rest
 * count in *ignorados) and hands each to `cb`. Returns how many. */
int  ass_render_read_folder_sources(const char *dir,
                                void (*cb)(const char *name_str, const void *data,
                                           size_t size, void *u),
                                void *u, int *ignored);

#endif
