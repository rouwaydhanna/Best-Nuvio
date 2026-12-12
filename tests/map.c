// Crossing of the taste map (src/map.c), no network and no GL: the responses
// are excerpts in the real TMDB format, with the traps that matter —
// "vote_average" of last_episode_to_air before the root's, "name" of
// created_by[] before the title, and "results" in both keywords and
// recommendations of the series.
#include "map.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *MOVIE_A =
  "{\"adult\":false,\"backdrop_path\":\"/fundoA.jpg\","
  "\"belongs_to_collection\":{\"id\":9,\"name\":\"Colecao\",\"poster_path\":\"/col.jpg\"},"
  "\"genres\":[{\"id\":878,\"name\":\"Ficção científica\"},{\"id\":18,\"name\":\"Drama\"}],"
  "\"id\":157336,\"imdb_id\":\"tt0816692\",\"overview\":\"Uma equipe viaja\\tpelo espaço.\","
  "\"poster_path\":\"/posterA.jpg\",\"production_companies\":[{\"id\":1,\"name\":\"Estudio\"}],"
  "\"release_date\":\"2014-11-05\",\"title\":\"Interestelar\",\"vote_average\":8.4,\"vote_count\":35000,"
  "\"credits\":{\"cast\":[{\"id\":10297,\"name\":\"Matthew McConaughey\",\"profile_path\":\"/mm.jpg\"},"
  "{\"id\":83002,\"name\":\"Jessica Chastain\",\"profile_path\":null}],"
  "\"crew\":[{\"id\":525,\"name\":\"Christopher Nolan\",\"job\":\"Director\",\"profile_path\":\"/cn.jpg\"},"
  "{\"id\":999,\"name\":\"Hans Zimmer\",\"job\":\"Original Music Composer\"}]},"
  "\"keywords\":{\"keywords\":[{\"id\":4379,\"name\":\"time travel\"},{\"id\":3801,\"name\":\"space travel\"},"
  "{\"id\":7777,\"name\":\"wormhole\"}]},"
  "\"recommendations\":{\"page\":1,\"results\":["
  "{\"id\":27205,\"title\":\"A Origem\",\"media_type\":\"movie\",\"poster_path\":\"/inc.jpg\","
  "\"release_date\":\"2010-07-15\",\"vote_average\":8.4,\"vote_count\":36000,\"genre_ids\":[28,878],"
  "\"overview\":\"Sonhos dentro de sonhos.\"},"
  "{\"id\":286217,\"title\":\"Perdido em Marte\",\"media_type\":\"movie\",\"poster_path\":\"/mar.jpg\","
  "\"release_date\":\"2015-09-30\",\"vote_average\":7.7,\"vote_count\":20000,\"genre_ids\":[18,878]},"
  "{\"id\":1,\"title\":\"Sem poster\",\"media_type\":\"movie\",\"poster_path\":null}"
  "]}}";

static const char *MOVIE_B =
  "{\"genres\":[{\"id\":878,\"name\":\"Ficção científica\"},{\"id\":9648,\"name\":\"Mistério\"}],"
  "\"id\":77,\"imdb_id\":\"tt0209144\",\"poster_path\":\"/amn.jpg\",\"release_date\":\"2000-10-11\","
  "\"title\":\"Amnésia\",\"vote_average\":8.2,\"vote_count\":14000,"
  "\"credits\":{\"cast\":[{\"id\":529,\"name\":\"Guy Pearce\"}],"
  "\"crew\":[{\"id\":525,\"name\":\"Christopher Nolan\",\"job\":\"Director\"}]},"
  "\"keywords\":{\"keywords\":[{\"id\":4379,\"name\":\"time travel\"},{\"id\":1,\"name\":\"memory\"}]},"
  "\"recommendations\":{\"results\":["
  "{\"id\":27205,\"title\":\"A Origem\",\"media_type\":\"movie\",\"poster_path\":\"/inc.jpg\","
  "\"release_date\":\"2010-07-15\",\"vote_average\":8.4,\"vote_count\":36000,\"genre_ids\":[28,878]},"
  "{\"id\":1124,\"title\":\"O Grande Truque\",\"media_type\":\"movie\",\"poster_path\":\"/pre.jpg\","
  "\"release_date\":\"2006-10-17\",\"vote_average\":8.2,\"vote_count\":16000,\"genre_ids\":[18,9648]}"
  "]}}";

static const char *SERIES_C =
  "{\"backdrop_path\":\"/dk.jpg\",\"created_by\":[{\"id\":5001,\"name\":\"Baran bo Odar\",\"profile_path\":\"/bo.jpg\"}],"
  "\"first_air_date\":\"2017-12-01\",\"genres\":[{\"id\":18,\"name\":\"Drama\"},{\"id\":9648,\"name\":\"Mistério\"}],"
  "\"id\":70523,\"last_episode_to_air\":{\"id\":5,\"name\":\"O Paraíso\",\"vote_average\":3.1},"
  "\"name\":\"Dark\",\"overview\":\"Uma cidade pequena.\",\"poster_path\":\"/dark.jpg\",\"vote_average\":8.4,"
  "\"vote_count\":7000,"
  "\"credits\":{\"cast\":[{\"id\":6001,\"name\":\"Louis Hofmann\"}]},"
  "\"keywords\":{\"results\":[{\"id\":4379,\"name\":\"time travel\"},{\"id\":2,\"name\":\"small town\"}]},"
  "\"recommendations\":{\"results\":[{\"id\":66732,\"name\":\"Stranger Things\",\"media_type\":\"tv\","
  "\"poster_path\":\"/st.jpg\",\"first_air_date\":\"2016-07-15\",\"vote_average\":8.6,\"vote_count\":17000,"
  "\"genre_ids\":[18,9648]}]}}";

static const char *CREDITS =
  "{\"cast\":[{\"id\":3,\"title\":\"Cameo\",\"media_type\":\"movie\",\"poster_path\":\"/c.jpg\",\"vote_count\":900}],"
  "\"crew\":[{\"id\":157336,\"title\":\"Interestelar\",\"media_type\":\"movie\",\"job\":\"Director\","
  "\"poster_path\":\"/posterA.jpg\",\"vote_count\":35000,\"release_date\":\"2014-11-05\"},"
  "{\"id\":155,\"title\":\"Batman: O Cavaleiro das Trevas\",\"media_type\":\"movie\",\"job\":\"Director\","
  "\"poster_path\":\"/tdk.jpg\",\"vote_count\":33000,\"vote_average\":8.5,\"release_date\":\"2008-07-16\"},"
  "{\"id\":156,\"title\":\"Produzido\",\"media_type\":\"movie\",\"job\":\"Producer\","
  "\"poster_path\":\"/p.jpg\",\"vote_count\":99000}]}";

int main(void) {
  static MapSeed s[3];
  static MapCredits cred[1];
  static Map m;
  int i, foundOrigin = 0;

  memset(s, 0, sizeof s);
  assert(map_read_detail(MOVIE_A, 0, &s[0]));
  assert(!strcmp(s[0].work.title_text, "Interestelar"));
  assert(s[0].work.tmdb == 157336 && s[0].work.year == 2014 && s[0].work.rating == 84);
  assert(!strcmp(s[0].work.imdb, "tt0816692"));
  assert(strchr(s[0].work.synopsis, '\t') == NULL);
  assert(!strcmp(s[0].work.poster, "https://image.tmdb.org/t/p/w185/posterA.jpg"));
  assert(s[0].nGen == 2 && s[0].gen[0].id == 878);
  assert(s[0].nKw == 3);
  assert(s[0].nPeople == 3 && s[0].people[0].direction == 1 && !strcmp(s[0].people[0].name_str, "Christopher Nolan"));
  assert(s[0].nRec == 2);   // the one without a poster stays out
  assert(s[0].rec[0].nGen == 2 && s[0].rec[0].genres[1] == 878);

  assert(map_read_detail(MOVIE_B, 0, &s[1]));
  assert(map_read_detail(SERIES_C, 1, &s[2]));
  // The /tv trap: name and rating are the ROOT's, not the episode's.
  assert(!strcmp(s[2].work.title_text, "Dark") && s[2].work.rating == 84);
  assert(!strcmp(s[2].work.kind, "series") && s[2].work.year == 2017);
  assert(s[2].nKw == 2 && s[2].nRec == 1 && s[2].people[0].direction == 1);
  assert(!strcmp(s[2].rec[0].o.kind, "series"));
  for (i = 0; i < 3; i++) s[i].when = 1;

  assert(map_read_credits(CREDITS, 1, &cred[0]) == 2);
  assert(cred[0].works[0].votes >= cred[0].works[1].votes);
  cred[0].person = 525;

  map_cross(s, 3, cred, 1, NULL, 0, &m);
  assert(m.state == MAP_CROSSED && m.nNo == 3);
  assert(m.nBridges >= 2);
  // Inception is recommended by both of Nolan's: it is the strongest bridge.
  assert(!strcmp(m.bridges[0].work.title_text, "A Origem"));
  assert((m.bridges[0].a == 0 && m.bridges[0].b == 1));
  assert(m.bridges[0].elo == MAP_ELO_THEME);
  assert(!strcmp(m.bridges[0].reason, "time travel"));
  for (i = 0; i < m.nBridges; i++) {
    int j;
    for (j = i + 1; j < m.nBridges; j++)
      assert(m.bridges[i].work.tmdb != m.bridges[j].work.tmdb);
    if (!strcmp(m.bridges[i].work.title_text, "Interestelar")) foundOrigin = 1;
  }
  assert(!foundOrigin);    // a seed never comes back as a suggestion
  assert(m.nThreads == 1 && !strcmp(m.threads[0].name_str, "Christopher Nolan"));
  assert(m.threads[0].n == 2 && m.threads[0].direction == 1);
  // Interstellar has already been watched: the next one on the thread is Batman.
  assert(m.threads[0].hasNext && m.threads[0].next.tmdb == 155);
  assert(m.nThemes >= 1 && !strcmp(m.themes[0].name_str, "time travel") && m.themes[0].n == 3);
  assert(m.yearMin == 2000 && m.yearMax >= 2017);
  assert(map_theme_name("wormhole") == NULL);   // no translation: does not become a theme

  // A title already started outside the seeds does not become a bridge.
  { unsigned v = map_hash_title("A Origem");
    map_cross(s, 3, cred, 1, &v, 1, &m);
    for (i = 0; i < m.nBridges; i++) assert(strcmp(m.bridges[i].work.title_text, "A Origem"));
    for (i = 0; i < m.nLuck; i++) assert(strcmp(m.luck[i].title_text, "A Origem")); }

  // Only one seed: there is still something to suggest (a == b).
  map_cross(s, 1, NULL, 0, NULL, 0, &m);
  assert(m.nBridges >= 1 && m.bridges[0].a == 0 && m.bridges[0].b == 0);

  // Nothing: empty map, without overflowing.
  map_cross(s, 0, NULL, 0, NULL, 0, &m);
  assert(m.state == MAP_EMPTY && m.nBridges == 0);

  puts("mapa: ok");
  return 0;
}
