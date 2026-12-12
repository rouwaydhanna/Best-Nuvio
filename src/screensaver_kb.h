// SCREENSAVER MOTION (Ken Burns), pure: no GL, no clock, no state. Lives
// apart from screensaver.c so tests/screensaver_movement.c can walk it frame by
// frame without the rest of the app.
#ifndef NV_SCREENSAVER_KB_H
#define NV_SCREENSAVER_KB_H

// How long a picture fades into the next one, in ms.
#define SCREENSAVER_FADE_MS 1600.0

// The step (0..1, never reaching 1) after a picture has been on for `ms`,
// when each picture is meant to stay `swapMs`.
float screensaver_kb_step(double ms, int swapMs);
// The picture's rectangle (layout px, fractional) at step `p`, for an image
// of aspect `ar`. kb = { zoom0, zoom1, panX0, panX1, panY0, panY1 }, zoom >= 1
// and |pan| <= 1, so every step covers the whole screen.
void  screensaver_kb_rect(const float kb[6], float p, float ar, float *x, float *y,
                       float *w, float *h);

#endif
