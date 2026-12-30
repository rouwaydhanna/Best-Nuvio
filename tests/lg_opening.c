// See lg_opening.sh. With -DLIB a pretend LG library, with -DPLUGIN a pretend plugin.
#include <gst/gst.h>
#include <unistd.h>
#ifdef LIB
// A library that wants GStreamer as it is opened, while another thread is just starting it.
__attribute__((constructor)) static void opened(void) { gst_init_check(NULL, NULL, NULL); }
#elif defined(PLUGIN)
// One of GStreamer's plugins, slow to open as on a TV.
__attribute__((constructor)) static void opened(void) { usleep(60000); }
#else
#include "starfish.h"
#include "truehd_out.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
char *data_path(char *dst, unsigned size, const char *name);
char *data_path(char *dst, unsigned size, const char *name) { snprintf(dst, size, "/tmp/%s", name); return dst; }
int truehd_test_call(const char *method, const char *load, char *reply, size_t size);
int truehd_test_call(const char *method, const char *load, char *reply, size_t size) { (void)method; (void)load; (void)size; reply[0] = 0; return 0; }
int truehd_test_earc(long *v);
int truehd_test_earc(long *v) { (void)v; return 0; }
static volatile int done;
static void *player(void *u) { starfish_has(); done = 1; return u; }
int main(void) {
  pthread_t t;
  truehd_open("none");                    // starts GStreamer on its thread
  usleep(50000);
  pthread_create(&t, NULL, player, NULL);
  for (int i = 0; i < 2000 && !(done && truehd_state() >= THD_READY); i++) usleep(10000);
  printf("lg_opening: %s\n", done && truehd_state() >= THD_READY ? "ok" : "FAIL, the two stand still");
  fflush(stdout);
  _exit(!(done && truehd_state() >= THD_READY));
}
#endif
