// TASTE MAP: what the person watched, crossed by what the stories have in
// common. It is the DATA layer of the Explorar screen (explore.c only draws).
//
// WHERE EACH THING COMES FROM
//   Seeds     local progress (prog_read, most recent first), catalog items
//             with progress or on the list, salvos.txt. With none of that,
//             the catalog's strongest titles — the map never opens empty.
//   Crossings TMDB, one call per seed with append_to_response of
//             keywords, credits and recommendations (+ /find to get out of IMDb).
//             A person who crosses two seeds gets a /combined_credits.
//   Fallback  without a TMDB key (or without network), the same crossing runs only on
//             what the catalog already has: genres, directing and cast of the CatItem, and the
//             catalog itself as a source of candidates.
//
// COST. Local assembly runs on the main thread and is cheap (dozens of items,
// no file, no network). Everything that uses the network or reads/writes the disk cache runs
// on its own thread; drawing only copies the published portrait when the revision
// changes. The cache (data_dir()/explorar-mapa.txt) keeps the ALREADY PARSED data of each
// seed for 7 days, so the second opening does no network at all.
#ifndef NV_MAP_H
#define NV_MAP_H

#define MAP_NO_MAX    8
#define MAP_BRIDGE_MAX  6
#define MAP_THREAD_MAX    2
#define MAP_THEME_MAX   5
#define MAP_LUCK_MAX  16

#define MAP_KW_MAX     20
#define MAP_GEN_MAX    6
#define MAP_PEOPLE_MAX  10
#define MAP_REC_MAX    16
#define MAP_CRED_MAX   6

typedef struct {
  char imdb[24];        // "tt..." when known
  long tmdb;            // 0 = desconhecido
  char kind[8];         // "movie" | "series"
  char title_text[120];
  char poster[200];     // URL pronta
  char bg[200];      // backdrop, URL pronta
  char synopsis[300];
  int  year;             // 0 = desconhecido
  int  rating;            // 0..100 (vote_average * 10)
  int  votes;
  int  catIndex;       // index in cat_item at assembly time; -1 = outside
} MapWork;

// What links two seeds, from the most specific to the vaguest.
enum {
  MAP_ELO_NOTHING = 0,
  MAP_ELO_THEME,        // TMDB keyword in common ("viagem no tempo")
  MAP_ELO_PERSON,      // same person in directing or cast
  MAP_ELO_GENRE,      // mesmo genero
  MAP_ELO_DOUBLE,       // TMDB recommends Z from BOTH
  MAP_ELO_DECADE       // just the same decade
};

enum {
  MAP_ORIGIN_WATCHED = 0,  // progresso >= 90%
  MAP_ORIGIN_PROGRESS,
  MAP_ORIGIN_LIST,
  MAP_ORIGIN_HIGH        // no history: the best of the catalog
};

typedef struct {
  int a, b;             // seeds; a == b when there is only one
  MapWork work;        // the story that crosses the two
  int elo;              // MAPA_ELO_*
  char reason[64];      // the link's value: theme, name, genre, decade
  int force;
} MapBridge;

typedef struct {
  long id;              // the person's TMDB id; negative = name only (local fallback)
  char name_str[64];
  char photo[200];
  int  direction;         // 1 = direcao/criacao, 0 = atuacao
  int  seeds[MAP_NO_MAX];
  int  n;
  MapWork next;     // THEIR next title that the person has not yet seen
  int  hasNext;
} MapThread;

typedef struct {
  char name_str[48];
  int  n;
  unsigned mask;     // bit i = semente i
} MapTheme;

enum { MAP_EMPTY = 0, MAP_LOCAL, MAP_CROSSED };

typedef struct {
  unsigned revision;
  int state;           // MAP_EMPTY | MAP_LOCAL | MAP_CROSSED
  int loading;       // 1 while the TMDB thread is working
  int nNo;
  MapWork no[MAP_NO_MAX];
  int noOrigin[MAP_NO_MAX];
  int nBridges;          // pontes[0] is the center's "next story"
  MapBridge bridges[MAP_BRIDGE_MAX];
  int nThreads;
  MapThread threads[MAP_THREAD_MAX];
  int nThemes;
  MapTheme themes[MAP_THEME_MAX];
  int nLuck;
  MapWork luck[MAP_LUCK_MAX];
  int yearMin, yearMax;
} Map;

// Builds the local map right away (main thread) and, if there is a TMDB key, fires
// the thread that does the real crossing. Call when opening the screen. Repeating with the same
// seeds does not redo the network.
void map_request(void);

// Copies the published portrait when the revision differs from `*revisao`.
// 1 when it copied (and updates `*revisao`).
int  map_copy(Map *dst, unsigned *revision);

// Logout: erases the disk cache and the in-memory portrait.
void map_forget(void);

// ---------------------------------------------------------------------------
// FROM HERE DOWN: pure parts, exposed for tests/map.c.

typedef struct { long id; char name_str[48]; } MapTag;
typedef struct { long id; char name_str[64]; char photo[200]; int direction; } MapPerson;
typedef struct { MapWork o; long genres[MAP_GEN_MAX]; int nGen; } MapRec;

typedef struct {
  MapWork work;
  int origin;
  long long when;                     // time() of the TMDB read; 0 = local
  MapTag gen[MAP_GEN_MAX]; int nGen;
  MapTag kw[MAP_KW_MAX];   int nKw;
  MapPerson people[MAP_PEOPLE_MAX]; int nPeople;
  MapRec rec[MAP_REC_MAX];      int nRec;
} MapSeed;

typedef struct {
  long person;
  MapWork works[MAP_CRED_MAX];
  int n;
} MapCredits;

// Reads the response of /movie|tv/<id>?append_to_response=keywords,credits,
// recommendations. `serie` picks the TV field names. Preserves what was already
// in `s->obra` when the response does not bring the field. 1 when it read.
int  map_read_detail(const char *json, int series2, MapSeed *s);
// /person/<id>/combined_credits: up to MAP_CRED_MAX works, the most voted,
// of the right department (crew/Director when `direcao`, otherwise cast).
int  map_read_credits(const char *json, int direction, MapCredits *c);
// The crossing. `vistos` are title hashes (map_hash_title) that can never
// become a suggestion — what the person already started outside the seeds.
void map_cross(const MapSeed *s, int n, const MapCredits *cred,
                 int nCred, const unsigned *watched2, int nWatched, Map *m);
unsigned map_hash_title(const char *title_text);
// TMDB keyword (always in English) in Portuguese, which is the i18n()
// key. NULL when the word is not in the table: better not to show it than to
// mix raw English into a Portuguese sentence.
const char *map_theme_name(const char *kw);

// Only for screenshots (tests/explore_shot.c): publishes a ready crossing, without
// network, as if the TMDB thread had finished.
void map_publish_test(const MapSeed *s, int n, const MapCredits *c, int nc);

#endif
