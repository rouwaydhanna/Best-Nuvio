#ifndef NUVIO_SERIES_ALIAS_H
#define NUVIO_SERIES_ALIAS_H

#include <ctype.h>
#include <string.h>
#include "catalog.h"

// The catalog may list each Monster arc as an independent series.
// Cinemeta and the stream addons index the four arcs under the parent series.
// Requiring the franchise name avoids confusing documentaries about the same
// people with those arcs. The identity and the card art remain intact.
static inline int series_alias_contains(const char *text, const char *part) {
  size_t n = strlen(part);
  if (!text || !n) return 0;
  for (; *text; text++) {
    size_t i = 0;
    while (i < n && text[i] &&
           tolower((unsigned char)text[i]) == tolower((unsigned char)part[i])) i++;
    if (i == n) return 1;
  }
  return 0;
}

static inline int series_alias_monster_season(const char *title_text) {
  if (!title_text || (!series_alias_contains(title_text, "monstro") &&
                  !series_alias_contains(title_text, "monster"))) return 0;
  if (series_alias_contains(title_text, "dahmer")) return 1;
  if (series_alias_contains(title_text, "menendez")) return 2;
  if (series_alias_contains(title_text, "gein")) return 3;
  if (series_alias_contains(title_text, "borden")) return 4;
  return 0;
}

static inline int series_alias_apply(CatItem *item) {
  int season;
  if (!item || strcmp(item->kind, "series") || item->imdbSource[0]) return 0;
  season = series_alias_monster_season(item->title_text);
  if (!season) return 0;
  strcpy(item->imdbSource, "tt13207736");
  item->seasonSource = season;
  return 1;
}

// O card publicado pela conta e uma serie independente, mesmo quando os
// addons de streams so conhecem a temporada equivalente da antologia.
static inline int series_alias_monster_card_season(const CatItem *item) {
  static const char mother[] = "tt13207736";
  if (!item || strcmp(item->kind, "series") ||
      strcmp(item->imdbSource, mother) ||
      (!strncmp(item->imdb, mother, sizeof mother - 1) &&
       (!item->imdb[sizeof mother - 1] || item->imdb[sizeof mother - 1] == ':')))
    return 0;
  return series_alias_monster_season(item->title_text);
}

#endif
