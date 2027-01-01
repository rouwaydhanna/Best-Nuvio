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
//
#ifndef NV_SOURCE_FILTER_H
#define NV_SOURCE_FILTER_H
#include "streams.h"

// FAKES (Roro, 2026-12-25, on the day "Werwulf" opened in cinemas): three sources, all
// the same trick, a file called readme.mkv that plays a couple of minutes. What the
// lists of 188 films from that day showed (36,517 sources):
//   - 24 films had such a file, 31 in all, none older than this year, each named after
//     a release group that did not make it. No real file is called that;
//   - a film that is out has 18 sources or more that say where they come from (WEB-DL,
//     BluRay...). One still only in cinemas has 0 to 5, next to a pile of recordings,
//     and those that say nothing ("Film (2026) (1080P)") are recordings too;
//   - under about 2 MB a minute it is a sample, a trailer or an extra.
// What gets past these is caught by its length once it opens: see source_wrong_length.

// A source that states fewer seeders than this is hidden. One that states none
// (direct links, most debrid ones) is unknown, not zero, and stays.
#define SOURCE_MIN_SEEDERS 3
// Fewer good sources than this for a title count as no source at all. The same torrent
// from two add-ons is one.
#define SOURCE_MIN_GOOD    3
// The same for a film with no home release yet. A real leak is copied by everybody
// within hours; a handful that say WEB-DL are not one. In the lists above, films only in
// cinemas had up to 5 and films that are out had 18 or more. Was 5 until "Dune: Part
// Three" (2027-01-01), where an add-on that hides the name readme.mkv adds to them.
#define SOURCE_MIN_EARLY  10
// From here on, that many sources that say where they come from are proof enough that
// the film is out: nobody needs to be asked.
#define SOURCE_HOME_SURE  10

typedef struct {
  int cam;     // recorded in a cinema
  int seeds;   // fewer than SOURCE_MIN_SEEDERS
  int fake;    // not the film: a lure, far too small, or found out by playing it
  int early;   // says nothing about where it comes from, and the film is only in cinemas
  int few;     // good ones, dropped for being fewer than the minimum
  int onlyCinema;   // 1 = the film has no home release yet, as far as is known
} SourceHidden;

// What is known about the title. All zero = nothing: an episode.
typedef struct {
  int film;
  int minutes;      // running time, 0 = unknown
  int onlyCinema;   // home_release.h: 1 no home release yet, 0 it is out, -1 unknown
  int (*known)(const Stream *s, void *ctx);   // fake_sources.h: seen to be a fake before
  void *ctx;
} SourceRules;

// 1 when the text says the file was recorded in a cinema: CAM, HDCAM, TS,
// TELESYNC, TC, TELECINE, PreDVD.
int source_text_cam(const char *text);
// The same for every text of a source.
int source_is_cam(const Stream *s);
int source_few_seeders(const Stream *s);
// The file is named like bait ("readme.mkv") and not like a film.
int source_is_lure(const Stream *s);
// Too few MB for a film of that many minutes. 0 when either is unknown.
int source_too_small(const Stream *s, int minutes);
// Says it was made from a home release: WEB-DL, BluRay, HDTV...
int source_says_home(const Stream *s);
// A film's trailer, by its name: "Dune Part 3 (2026) Official Teaser Trailer". Not a film
// that is called so, and not a copy that has the trailer as an extra ("+ Trailer").
int source_is_trailer(const Stream *s);
// How many recordings there are. Stops counting at `enough`.
int source_cams(const Stream *list, int n, int enough);
// From this many recordings on, a film may still be in cinemas whatever else is there.
#define SOURCE_CAM_PILE 3
// How many of a film's list say so and can be believed: no bait (nor the same torrent from
// an add-on that hides the bait's name), trailers, recordings or files nobody shares.
// Stops counting at `enough`.
int source_home_copies(const Stream *list, int n, int enough);
// The torrent's hash, from the source or from its link: 40 letters, or "".
void source_hash(const Stream *s, char dst[41]);

// Takes the bad ones out of `list` in place, keeping the order, and returns how
// many stay. Fills `h`, except for h->few. `r` NULL = nothing is known.
int source_filter(Stream *list, int n, const SourceRules *r, SourceHidden *h);
// Are those that stayed enough to trust? The caller asks, because only it knows
// whether every add-on has answered.
int source_enough(const Stream *list, int n, const SourceHidden *h);

// IS WHAT IS PLAYING THE TITLE AT ALL? Its length in seconds against the running time
// (`minutes`, 0 = unknown). Far below it, it is a fake, a sample or the service's own
// notice. A film split in two or three files is not.
int source_wrong_length(double sec, int minutes, int episode);
// ...and is it the file's fault for good? A service's notice ("still downloading") is
// also short, two minutes at most, and tomorrow the same source plays the film.
int source_fake_for_good(double sec, int minutes, int episode);
#endif
