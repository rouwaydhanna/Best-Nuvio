// WHICH SOURCE IS THE BEST ONE: "Best for this TV", and what Play starts by itself.
//
// Roro, 2026-12-25: "What I prioritize is first of all the source works, second of all
// it has the audio and subtitles I wish, third of all it has the absolute best image and
// audio." And on seeders: "too low is a warning sign but that's it. I would still pick
// the better quality over many seeders."
//
// So a source is compared on three things, and the next one only counts between sources
// that are equal on the one before:
//
//   1. WHAT IS AGAINST IT (SOURCE_NOT_*, the worst one first): over the "Maximum
//      quality" setting, a file this TV can't play, one that didn't open a while ago, not
//      downloaded yet, Dolby Vision that
//      turns green and purple, sound this TV can't play, another language, too heavy to stream, few seeders.
//   2. RESOLUTION, and in 4K HDR before SDR.
//   3. QUALITY, one number: the data the picture gets for its format, where it was
//      copied from, the sound, and a little for the seeders. Twice the data is worth
//      100, the best sound 40 and all the seeders in the world 24: the picture decides,
//      the sound decides between similar pictures and seeders between near equals.
//      A copy that carries other languages besides the title's own gives a part of it
//      back: its extra data is sound nobody here listens to.
//
// Everything is read from the names the add-on sends: a guess, like every badge.
#ifndef NV_SOURCE_RANK_H
#define NV_SOURCE_RANK_H
#include "streams.h"
#include "mkv.h"

// What the person wants, and what is known of the title.
typedef struct {
  char audio[16];       // the audio language wanted, "" = any
  char original[16];    // the title's own language, "" = not known
  int  own;             // the title's own language is the one wanted, known yet or not
  int  minutes;         // how long it runs, 0 = not known
  int  series;          // an episode, for a guess when `minutes` is 0
  int  speedKbps;       // the most the connection carries: the speed test, or a film that kept stopping. 0 = not known
  int  provenKbps;      // the heaviest film that played through here, 0 = none
  int  maxHeight;       // the "Maximum quality" setting, 0 = none
  int  vision;          // our own film player is on: Dolby Vision out of an MKV too (film_out.h)
  int  truehd;          // and the soundbar gets the TrueHD of one
} SourceWish;

enum {
  SOURCE_NOT_SEEDED   = 1,     // fewer than SOURCE_RANK_FEW seeders
  SOURCE_NOT_CLEAN    = 2,     // somebody's subtitles are burned into the picture
  SOURCE_NOT_LIGHT    = 4,     // more data per second than the TV or the connection takes
  SOURCE_NOT_SURE     = 8,     // a dub is wanted and the name says nothing of it
  SOURCE_NOT_LANGUAGE = 16,    // it names its languages, and the wanted one isn't there
  SOURCE_NOT_HEARD    = 32,    // looked at, and its only sound is one this TV can't play
  SOURCE_NOT_COLORED  = 64,    // its colors may come out green and purple
  SOURCE_NOT_READY    = 128,   // the debrid service has to download it first
  SOURCE_NOT_OPENED   = 256,   // a while ago it played the service's notice instead
  SOURCE_NOT_PLAYABLE = 512,   // a picture this TV can't show, or a cinema recording
  SOURCE_NOT_WANTED   = 1024   // over the "Maximum quality" setting
};
// The red dot of the Sources list.
#define SOURCE_RANK_FEW 5

// Reads the texts of `s` into s->facts. Once per source, when it arrives.
void source_facts(Stream *s);

// "Blu-ray remux, 55 Mbps": what is known of its picture.
void source_kind_text(const Stream *s, const SourceWish *w, char *dst, size_t size);
// Is there an audio track in the file that is heard here, in the language `audio` ("" =
// any)? `truehd` as in SourceWish. 1 = yes, 0 = no, -1 = no audio track was read. Told by the
// start of the file (mkv.h).
int  source_has_sound(const MkvTrack *t, int n, const char *audio, int truehd);

int  source_against(const Stream *s, const SourceWish *w);       // SOURCE_NOT_* together
long source_rank(const Stream *s, const SourceWish *w);          // more is better
// Average Mbps x 1000 of the file, 0 when its size or the running time is not known.
int  source_kbps(const Stream *s, const SourceWish *w);

// Why list[best] stands first, in a few words. "" when there is nothing to compare with.
// out[i] = 1 leaves a source out of the comparison: it was tried and didn't work.
void source_why(const Stream *list, int n, int best, const unsigned char *out, const SourceWish *w, char *dst, size_t size);
// What keeps this one from being first: the worst of source_against(). "" for nothing.
void source_drawback(const Stream *s, const SourceWish *w, char *dst, size_t size);

// THE SAME IN PLAIN WORDS, for the list (2.19). The heaviest file that plays well here:
int  source_limit_kbps(const Stream *s, const SourceWish *w);
// "4K Dolby Vision", "1080p": what a source is called.
void source_title(const Stream *s, const SourceWish *w, char *dst, size_t size);
// What speaks for list[best], one thing a line, at most `max`. Returns how many.
#define SOURCE_TICK 96
int  source_ticks(const Stream *list, int n, int best, const unsigned char *out, const SourceWish *w, char (*dst)[SOURCE_TICK], int max);
// Only what is different about `s` next to `best` (NULL = nothing to compare it with).
// Returns 1 when that is a warning.
int  source_difference(const Stream *s, const Stream *best, const SourceWish *w, char *dst, size_t size);
#endif
