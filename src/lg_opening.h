// LG'S AND GSTREAMER'S LIBRARIES ARE OPENED ONE AFTER THE OTHER, never by two threads at once.
//
// The Dolby Vision test did both at the same moment and stood still on a C4 (Roro,
// 2026-12-30: "stuck on asking the tv"); after a new start it worked. The likely reason:
// dlopen holds the loader's lock while a library sets itself up, gst_init holds GStreamer's
// while it opens its plugins, and each waited for the other's (tests/lg_opening.sh builds
// that case). Whoever opens one of them holds this one first.
#ifndef NV_LG_OPENING_H
#define NV_LG_OPENING_H
#include <pthread.h>
__attribute__((weak)) pthread_mutex_t lg_opening = PTHREAD_MUTEX_INITIALIZER;
#endif
