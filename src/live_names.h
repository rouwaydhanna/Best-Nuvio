// What a channel list writes about a channel, in order: its name without the quality and the
// country around it, which country it belongs to, what it mostly shows. Text in, text out:
// no network, no disk, no state. Used by live_store.c and live_guide.c.
#ifndef NV_LIVE_NAMES_H
#define NV_LIVE_NAMES_H

// What a channel or a program is. LK_OTHER has no group of its own.
enum { LK_OTHER = 0, LK_FILM, LK_SERIES, LK_SPORT, LK_NEWS, LK_KIDS, LK_N };

// "SE: SVT1 FHD [Not 24/7]" -> "SVT1". `quality`: 0 (low) to 5 (4K), 2 when nothing is said.
// Returns 0 when it is not a channel at all ("##### SWEDEN #####", an empty name).
int live_name_clean(const char *raw, char *dst, unsigned size, int *quality);

// The same channel under two spellings gives the same key: letters and digits only, small,
// without accents, without the quality at the end. "TV 4 HD" and "Tv4" -> "tv4".
void live_name_key(const char *name, char *dst, unsigned size);

// A country out of whatever the list has: its id ("SVT1.se@SD", "Frasier.us@CA"), the title
// of its group ("SE| SPORT", "Sweden", "EU | SWEDEN HD"), its name ("SE: SVT1"). Index into
// the table below, -1 = nobody says.
int live_country(const char *tvgId, const char *groupTitle, const char *rawName);
int live_country_of_code(const char *code);      // "se" -> index, -1
int live_country_of_link(const char *url);       // ".../countries/se.m3u" -> index, -1
const char *live_country_name(int i);            // "Sweden" (English; the screen translates)
const char *live_country_code(int i);            // "SE"
const char *live_country_guide(int i);           // "SE1": its file in the public guide, "" = none
int live_country_n(void);

int live_kind(const char *groupTitle, const char *name);   // LK_*, from words
// The same question for choosing channels, in finer words and with a place for everybody: lists
// write "Classic;Series", "UK| KIDS", "Religious". One answer, the word that says most.
enum { LT_OTHER = 0, LT_NEWS, LT_SPORTS, LT_FILMS, LT_SERIES, LT_SHOWS, LT_KIDS, LT_MUSIC, LT_DOCS, LT_LIFE, LT_FAITH, LT_SHOP, LT_N };
int live_topic(const char *groupTitle, const char *name);
const char *live_topic_name(int t);              // "Entertainment"
const char *live_topic_word(int t);              // "shows": what is written on the disk
int live_topic_of_word(const char *w);           // -1
int live_one_show(const char *name);             // it runs one show all day (live_once.c)

// From a program's own categories, each added with live_kind_add and then asked once.
typedef struct { unsigned seen; } LiveCats;
void live_cat_add(LiveCats *c, const char *category);
int  live_cat_kind(const LiveCats *c);

// Small letters without accents, for the search. Everything that is not a letter or a digit
// becomes one space.
void live_plain(const char *s, char *dst, unsigned size);
#endif
