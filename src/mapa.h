// TASTE MAP: what the person watched, crossed by what the stories have in
// common. It is the DATA layer of the Explorar screen (explorar.c only draws).
//
// WHERE EACH THING COMES FROM
//   Seeds     local progress (prog_ler, most recent first), catalog items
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
// changes. The cache (dados_dir()/explorar-mapa.txt) keeps the ALREADY PARSED data of each
// seed for 7 days, so the second opening does no network at all.
#ifndef NV_MAPA_H
#define NV_MAPA_H

#define MAPA_SEM_MAX    8
#define MAPA_PONTE_MAX  6
#define MAPA_FIO_MAX    2
#define MAPA_TEMA_MAX   5
#define MAPA_SORTE_MAX  16

#define MAPA_KW_MAX     20
#define MAPA_GEN_MAX    6
#define MAPA_GENTE_MAX  10
#define MAPA_REC_MAX    16
#define MAPA_CRED_MAX   6

typedef struct {
  char imdb[24];        // "tt..." when known
  long tmdb;            // 0 = desconhecido
  char tipo[8];         // "movie" | "series"
  char titulo[120];
  char poster[200];     // URL pronta
  char fundo[200];      // backdrop, URL pronta
  char sinopse[300];
  int  ano;             // 0 = desconhecido
  int  nota;            // 0..100 (vote_average * 10)
  int  votos;
  int  catIndice;       // index in cat_item at assembly time; -1 = outside
} MapaObra;

// What links two seeds, from the most specific to the vaguest.
enum {
  MAPA_ELO_NADA = 0,
  MAPA_ELO_TEMA,        // TMDB keyword in common ("viagem no tempo")
  MAPA_ELO_PESSOA,      // same person in directing or cast
  MAPA_ELO_GENERO,      // mesmo genero
  MAPA_ELO_DUPLA,       // TMDB recommends Z from BOTH
  MAPA_ELO_DECADA       // just the same decade
};

enum {
  MAPA_ORIGEM_VISTO = 0,  // progresso >= 90%
  MAPA_ORIGEM_ANDAMENTO,
  MAPA_ORIGEM_LISTA,
  MAPA_ORIGEM_ALTA        // no history: the best of the catalog
};

typedef struct {
  int a, b;             // seeds; a == b when there is only one
  MapaObra obra;        // the story that crosses the two
  int elo;              // MAPA_ELO_*
  char motivo[64];      // the link's value: theme, name, genre, decade
  int forca;
} MapaPonte;

typedef struct {
  long id;              // the person's TMDB id; negative = name only (local fallback)
  char nome[64];
  char foto[200];
  int  direcao;         // 1 = direcao/criacao, 0 = atuacao
  int  sementes[MAPA_SEM_MAX];
  int  n;
  MapaObra proxima;     // THEIR next title that the person has not yet seen
  int  temProxima;
} MapaFio;

typedef struct {
  char nome[48];
  int  n;
  unsigned mascara;     // bit i = semente i
} MapaTema;

enum { MAPA_VAZIO = 0, MAPA_LOCAL, MAPA_CRUZADO };

typedef struct {
  unsigned revisao;
  int estado;           // MAPA_VAZIO | MAPA_LOCAL | MAPA_CRUZADO
  int carregando;       // 1 while the TMDB thread is working
  int nSem;
  MapaObra sem[MAPA_SEM_MAX];
  int semOrigem[MAPA_SEM_MAX];
  int nPontes;          // pontes[0] is the center's "next story"
  MapaPonte pontes[MAPA_PONTE_MAX];
  int nFios;
  MapaFio fios[MAPA_FIO_MAX];
  int nTemas;
  MapaTema temas[MAPA_TEMA_MAX];
  int nSorte;
  MapaObra sorte[MAPA_SORTE_MAX];
  int anoMin, anoMax;
} Mapa;

// Builds the local map right away (main thread) and, if there is a TMDB key, fires
// the thread that does the real crossing. Call when opening the screen. Repeating with the same
// seeds does not redo the network.
void mapa_pedir(void);

// Copies the published portrait when the revision differs from `*revisao`.
// 1 when it copied (and updates `*revisao`).
int  mapa_copiar(Mapa *dst, unsigned *revisao);

// Logout: erases the disk cache and the in-memory portrait.
void mapa_esquecer(void);

// ---------------------------------------------------------------------------
// FROM HERE DOWN: pure parts, exposed for tests/mapa.c.

typedef struct { long id; char nome[48]; } MapaEtiqueta;
typedef struct { long id; char nome[64]; char foto[200]; int direcao; } MapaPessoa;
typedef struct { MapaObra o; long generos[MAPA_GEN_MAX]; int nGen; } MapaRec;

typedef struct {
  MapaObra obra;
  int origem;
  long long quando;                     // time() of the TMDB read; 0 = local
  MapaEtiqueta gen[MAPA_GEN_MAX]; int nGen;
  MapaEtiqueta kw[MAPA_KW_MAX];   int nKw;
  MapaPessoa gente[MAPA_GENTE_MAX]; int nGente;
  MapaRec rec[MAPA_REC_MAX];      int nRec;
} MapaSemente;

typedef struct {
  long pessoa;
  MapaObra obras[MAPA_CRED_MAX];
  int n;
} MapaCreditos;

// Reads the response of /movie|tv/<id>?append_to_response=keywords,credits,
// recommendations. `serie` picks the TV field names. Preserves what was already
// in `s->obra` when the response does not bring the field. 1 when it read.
int  mapa_ler_detalhe(const char *json, int serie, MapaSemente *s);
// /person/<id>/combined_credits: up to MAPA_CRED_MAX works, the most voted,
// of the right department (crew/Director when `direcao`, otherwise cast).
int  mapa_ler_creditos(const char *json, int direcao, MapaCreditos *c);
// The crossing. `vistos` are title hashes (mapa_hash_titulo) that can never
// become a suggestion — what the person already started outside the seeds.
void mapa_cruzar(const MapaSemente *s, int n, const MapaCreditos *cred,
                 int nCred, const unsigned *vistos, int nVistos, Mapa *m);
unsigned mapa_hash_titulo(const char *titulo);
// TMDB keyword (always in English) in Portuguese, which is the i18n()
// key. NULL when the word is not in the table: better not to show it than to
// mix raw English into a Portuguese sentence.
const char *mapa_tema_nome(const char *kw);

// Only for screenshots (tests/explorar_shot.c): publishes a ready crossing, without
// network, as if the TMDB thread had finished.
void mapa_publicar_teste(const MapaSemente *s, int n, const MapaCreditos *c, int nc);

#endif
