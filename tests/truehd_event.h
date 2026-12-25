// The pretend halves of LG's audio stack around module_appsrc_push_event, for
// tests/truehd_out.sh: EVENT_LIB is libaabase + libaudcommon, SINK_LIB the plugin that
// calls it. Built apart, because src/truehd_out.c steps in between the two.
#ifndef TRUEHD_EVENT_H
#define TRUEHD_EVENT_H
#include <string.h>
typedef struct { int lfe, rate, channels, dataRate, acmod, arrived; void *source; } Event;
int pretend_sink_says(void *source, Event *e);
#ifdef EVENT_LIB
static int *at(Event *e, const char *k) {
  return !strcmp(k, "ch-mapping-lfe-c") ? &e->lfe : !strcmp(k, "rate") ? &e->rate : !strcmp(k, "channels") ? &e->channels :
         !strcmp(k, "data-rate") ? &e->dataRate : &e->acmod;
}
int  module_appsrc_push_event(void *source, Event *e) { e->arrived++; e->source = source; return 4242; }
int  aud_event_value_get_bool(Event *e, const char *k, int d) { (void)d; return *at(e, k); }
void aud_event_value_set_bool(Event *e, const char *k, int v) { *at(e, k) = v; }
int  aud_event_value_get_int(Event *e, const char *k, int d) { (void)d; return *at(e, k); }
void aud_event_value_set_int(Event *e, const char *k, int v) { *at(e, k) = v; }
#endif
#ifdef SINK_LIB
int module_appsrc_push_event(void *source, Event *e);
int pretend_sink_says(void *source, Event *e) { return module_appsrc_push_event(source, e); }
#endif
#endif
