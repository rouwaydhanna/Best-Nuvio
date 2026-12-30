// Asking one of the TV's own services something and waiting for the answer, for a thread
// that may wait: src/truehd_out.c and src/dolby_out.c. The film player has its own way on
// the same bus (video.c), whose answers come by themselves.
#ifndef NV_TV_BUS_H
#define NV_TV_BUS_H
#include <stddef.h>

typedef struct TvBus TvBus;

// A name of our own on the bus, NEVER NONE: from a nameless caller UMI/register takes the
// TV's whole audio service down (measured by Native Jelly on a G6). `as` ends up behind
// "com.webos.avconnector.", which the role LG writes for a native app allows. NULL = no bus.
TvBus *tv_bus_open(const char *as);
void   tv_bus_close(TvBus *b);          // NULL is fine

// `method` without "luna://com.webos.". 1 = the service said yes; `reply` has its words
// either way, "" when it did not answer within `ms`.
int    tv_bus_ask(TvBus *b, const char *method, const char *load, char *reply, size_t size, int ms);
#endif
