// WHICH SOURCES ARE WORTH SHOWING (Roro, 2026-12-23: "I don't like webcam
// alternatives at all so those should not be shown. Sources with very few
// seeders should not be shown. A title with fewer than 3 sources is pointing at
// something being strange, so that title should be considered as no sources").
//
// The rules only; who applies them is streams.c (the list behind the Sources
// sheet, Play and the "Ready to play" line) and available.c (the badges on
// posters), both under Settings > Playback > "Hide bad sources". Movies and
// episodes only: a live channel with one source is normal.
//
// Pure: no SDL, no network, no settings.
#ifndef NV_SOURCE_FILTER_H
#define NV_SOURCE_FILTER_H
#include "streams.h"

// A source that states fewer seeders than this is hidden. One that states none
// (direct links, most debrid ones) is unknown, not zero, and stays.
#define SOURCE_MIN_SEEDERS 3
// Fewer good sources than this for a title count as no source at all.
#define SOURCE_MIN_GOOD    3

typedef struct {
  int cam;     // recorded in a cinema
  int seeds;   // fewer than SOURCE_MIN_SEEDERS
  int few;     // good ones, dropped for being fewer than SOURCE_MIN_GOOD
} SourceHidden;

// 1 when the text says the file was recorded in a cinema: CAM, HDCAM, TS,
// TELESYNC, TC, TELECINE, PreDVD.
int source_text_cam(const char *text);
// The same for every text of a source.
int source_is_cam(const Stream *s);
int source_few_seeders(const Stream *s);

// Takes the bad ones out of `list` in place, keeping the order, and returns how
// many stay. Adds to h->cam and h->seeds what went out. The minimum per title is
// the caller's: only it knows whether every add-on has answered.
int source_filter(Stream *list, int n, SourceHidden *h);
#endif
