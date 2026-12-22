/* Sends key presses to the X display (the Xvfb the preview runs in).
 *   tecla Down Down Return 1500 Escape
 * Words are X keysyms (Up Down Left Right Return Escape BackSpace F1 ...);
 * a number waits that many milliseconds. Each press is held 60 ms and
 * followed by 350 ms, roughly a person on a remote. "hold" before a key makes
 * it a long press (1.2 s): hold,Return
 * Build: cc key.c -o tecla -lX11 -lXtst (preview.sh does it). */
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
extern int XTestFakeKeyEvent(Display *, unsigned int, int, unsigned long);
int main(int c, char **v) {
  Display *d = XOpenDisplay(NULL);
  if (!d) { fprintf(stderr, "tecla: no X display (DISPLAY=%s)\n", getenv("DISPLAY")); return 1; }
  int hold = 0;
  for (int i = 1; i < c; i++) {
    if (!strcmp(v[i], "hold")) { hold = 1; continue; }
    KeySym k = XStringToKeysym(v[i]);
    if (k == NoSymbol) {
      char *end_pos; long ms = strtol(v[i], &end_pos, 10);
      if (*end_pos) { fprintf(stderr, "tecla: unknown key '%s'\n", v[i]); return 2; }
      usleep((useconds_t)ms * 1000); continue;
    }
    KeyCode kc = XKeysymToKeycode(d, k);
    XTestFakeKeyEvent(d, kc, 1, 0); XFlush(d); usleep(hold ? 1200000 : 60000);
    hold = 0;
    XTestFakeKeyEvent(d, kc, 0, 0); XFlush(d); usleep(350000);
  }
  XCloseDisplay(d);
  return 0;
}
