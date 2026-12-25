#define _GNU_SOURCE 1          // strcasestr
#include "scene_cast.h"
#include "catalog.h"
#include "data.h"
#include "discovery.h"
#include "face_memory.h"
#include "faces.h"
#include "guests.h"
#include "js.h"
#include "net.h"
#include "scene_book.h"
#include "scene_shelf.h"
#include "seekr.h"
#include "settings.h"
#include <SDL2/SDL_image.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <time.h>

#define LEARN_AFTER_MS  8000u   // the film first: it is still filling its buffer
#define LOOK_AFTER_MS    300u   // paused this long: not just a slip of the thumb
#define PLAY_BACK          2    // pictures around the place that plays, always looked at...
#define PLAY_AHEAD         4
#define PLAY_SOON          1    // ...and it is time again when this one has not been
#define PICTURES_LEARNED 240    // of a long film every second or third, spread out
#define TRY_AGAIN_MS   60000u
#define TRIES              3
#define REST_MOST_MS     400u
#define NEXT_REST_MS     800u   // the next episode is in no hurry: as long a rest as the work took
#define LOOKS_FROM        40    // new faces: then it is worth keeping what people look like
#define LATE_PROOF         6    // a late name has to hold for as many looks at other pictures
#define HANDS_MOST         3    // things done at once, and only while the film stands still
#define PEOPLE_MAX (CAT_CAST_MAX + GUESTS_MAX)
#define KNOWN_MAX  (PEOPLE_MAX * (FACE_PHOTOS * 2 + FACE_LOOKS))
_Static_assert(PEOPLE_MAX <= FACE_GROUPS_PEOPLE, "face_groups has no room");

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// What the draw thread wants, and what the worker found. Under the lock.
static struct {
  SceneFace people[PEOPLE_MAX];              // of the title that plays
  int nPeople;
  unsigned list;                             // changes with them
  unsigned show;                             // 0 = a film
  unsigned gen;                              // which title
  unsigned pause;                            // which question of who is there; 0 = nobody asks
  int still;                                 // the film stands still
  double pos, at;                            // now, and when it was asked
  Uint32 asked;                              // when it was
  int on, working;
  int pictures;                              // 0 = only the photos of the cast for now: the film is on its way
  // The episode after this one (scene_cast_next): seekr_title, 0 = none; the question to
  // Seekr, for the worker to take; and who is a guest in it.
  unsigned next;
  SeekrAsk *ask;
  SceneFace guests[GUESTS_MAX];
  int nGuests;
} want;
static SceneFace found[SCENE_CAST_MAX];
static int nFound;
static unsigned foundFor;                    // the question it answers
static struct { double from, to; unsigned list, pause, next, photos; Uint32 again; } rest;    // nothing to do in between
// Of the draw thread alone.
static struct { int idx, season, episode2; } title = { -1, 0, 0 };
static struct { int season, episode2; double dur; unsigned title; } coming;    // the episode after it
static Uint32 onSince, stillSince, listAt;
static unsigned pauses;
#define SAME_PLACE 6.0          // seconds: so close by, whoever was there stays until the answer comes

// --- the worker -------------------------------------------------------------------

typedef struct { SceneFace p[PEOPLE_MAX]; unsigned key[PEOPLE_MAX]; int n; } People;
// One film or episode: its pictures, and what is known of them.
typedef struct {
  unsigned title, film;                      // which one it is, and the number of its pictures
  unsigned id;                               // of this book alone
  SeekrReel *reel;
  SceneBook *book;
  Uint32 *bad;                               // of each picture: no luck with it before this
  int n, every;
  int looked, stored;                        // pictures looked at by now, and when it went to the shelf
  int keptAt;                                // faces, when the looks were kept
  int done;                                  // of the next episode: nothing is left to do
} Learned;
// Of the worker alone, and kept from one to the next: the same film may come back.
static struct {
  Learned now, next;                         // what plays, and the episode after it
  People people, guests;                     // of the one, and who is new in the other
  unsigned show, list, gen, bookGen;         // bookGen: the title the book is about
  FaceKnown known[KNOWN_MAX];
  int nKnown, stale;                         // stale: the names are to be made again
  unsigned heard, told;                      // the question that has an answer, and one that has all of it
  unsigned char held[PEOPLE_MAX];            // for how many answers in a row somebody has been in it
  Uint32 busy;
  int photos, faces, pictures, did, atOnce;   // since the worker started
} my;

// ONE THING TO DO, and who does it: the worker says what, and keeps all that is known to
// itself; the hands only look, which is the slow part. One hand while the film plays. While
// it stands still nobody needs the rest of the processor, and somebody waits for the names.
enum { DO_PICTURE, DO_PHOTO, DO_PHOTOS };    // a picture; a person's photo from the cast list; the others TMDB has
typedef struct {
  int taken;                                 // the worker's own mark
  int done;                                  // under `hands`
  int kind, soon, idle;                      // soon: the answer waits for it. idle: of the next episode
  Uint32 took;
  unsigned book; int picture; SDL_Surface *s; SceneSeen seen;
  SceneFace p; unsigned key;
  int ok, tried, room, n;                    // photos tried, that fit, and with a face in them
  FaceCode photo[FACE_PHOTOS], small[FACE_PHOTOS];
} Job;
static Job job[HANDS_MOST];
static pthread_mutex_t hands = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t handsDone = PTHREAD_COND_INITIALIZER;

static SDL_Surface *readable(SDL_Surface *s) {
  SDL_Surface *c;
  if (!s || s->format->format == SDL_PIXELFORMAT_ABGR8888) return s;
  c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  return c;
}

// One photo of somebody. 0 = it could not be had.
static int seePhoto(Job *j, const char *url) {
  long n = 0;
  char *jpg = net_download_bin(url, 10, &n);
  SDL_RWops *rw = jpg ? SDL_RWFromConstMem(jpg, (int)n) : NULL;
  SDL_Surface *s = readable(rw ? IMG_Load_RW(rw, 1) : NULL);
  int ok = s != NULL;
  Face f;
  if (s && j->n < j->room && faces_find(s->pixels, s->w, s->h, s->pitch, 1, &f, 1)) {
    float large[FACE_NUMBERS], small[FACE_NUMBERS];
    if (faces_describe(s->pixels, s->w, s->h, s->pitch, &f, large) && faces_describe_small(s->pixels, s->w, s->h, s->pitch, &f, small)) {
      face_code(large, j->photo[j->n]); face_code(small, j->small[j->n]); j->n++;
    }
  }
  if (s) SDL_FreeSurface(s);
  free(jpg);
  j->tried++;
  return ok;
}
static int seePhotos(Job *j) {
  char url[256], *body;
  const char *o;
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/person/%ld/images?api_key=%s", j->p.tmdb, desc_key_tmdb_fallback());
  if (!(body = net_download(url, 10))) return 0;
  // In TMDB's order, which is what most people like best; the one we have is among them.
  o = js_array(body, NULL, "profiles");
  for (int k = 1; o && k < FACE_PHOTOS && j->n < j->room; ) {
    const char *end = js_end(o);
    char path[128] = "";
    if (js_text(o, end, "file_path", path, sizeof path) && path[0] == '/' && !strstr(j->p.photo, path)) {
      snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w185%s", path);
      seePhoto(j, url); k++;
    }
    o = js_next(end);
  }
  free(body);
  return 1;
}
static void *hand(void *arg) {
  Job *j = arg;
  Uint32 t = SDL_GetTicks();
  if (j->kind == DO_PICTURE) scene_book_see(j->picture, j->s->pixels, j->s->w, j->s->h, j->s->pitch, &j->seen);
  else j->ok = j->kind == DO_PHOTO ? seePhoto(j, j->p.photo) : seePhotos(j);
  pthread_mutex_lock(&hands);
  j->took = SDL_GetTicks() - t; j->done = 1;
  pthread_cond_signal(&handsDone);
  pthread_mutex_unlock(&hands);
  return NULL;
}
static void begin(Job *j) {
  pthread_t t;
  j->taken = 1;
  if (!pthread_create(&t, NULL, hand, j)) pthread_detach(t); else hand(j);     // with the worker's low priority
}
static int atWork(void) { int n = 0; for (int i = 0; i < HANDS_MOST; i++) n += job[i].taken; return n; }
static int soonAtWork(void) { int n = 0; for (int i = 0; i < HANDS_MOST; i++) n += job[i].taken && job[i].soon; return n; }
static int pictureTaken(const Learned *f, int i) {
  for (int k = 0; k < HANDS_MOST; k++) if (job[k].taken && job[k].kind == DO_PICTURE && job[k].book == f->id && job[k].picture == i) return 1;
  return 0;
}
static int personTaken(unsigned key) {
  for (int k = 0; k < HANDS_MOST; k++) if (job[k].taken && job[k].kind != DO_PICTURE && job[k].key == key) return 1;
  return 0;
}

static int waiting(const FaceCard *c, int more) {
  return !(more ? c->more : c->main) && c->tries < TRIES && (!c->again || SDL_TICKS_PASSED(SDL_GetTicks(), c->again));
}
static void failed(FaceCard *c) { c->again = SDL_GetTicks() + TRY_AGAIN_MS; if (!c->again) c->again = 1; c->tries++; }

// Somebody's photo from the cast list, or all of the others TMDB has. 0 = nobody is waiting.
static int choosePerson(Job *j, const People *who, int more) {
  for (int i = 0; i < who->n; i++) {
    FaceCard *c = face_memory_card(who->key[i]);
    if ((more && !c->main) || !waiting(c, more) || personTaken(who->key[i])) continue;
    j->kind = more ? DO_PHOTOS : DO_PHOTO; j->p = who->p[i]; j->key = who->key[i]; j->room = FACE_PHOTOS - c->n;
    return 1;
  }
  return 0;
}
static void keepPhotos(const Job *j) {
  FaceCard *c = face_memory_card(j->key);
  for (int k = 0; k < j->n && c->n < FACE_PHOTOS; k++, c->n++) { memcpy(c->photo[c->n], j->photo[k], sizeof(FaceCode)); memcpy(c->small[c->n], j->small[k], sizeof(FaceCode)); }
  if (j->kind == DO_PHOTOS && j->ok) c->more = 1;
  else if (j->ok) { c->main = 1; c->tries = 0; c->again = 0; }
  else failed(c);
  if (j->kind == DO_PHOTO && (j->p.tmdb <= 0 || !desc_key_tmdb_fallback()[0])) c->more = 1;
  my.photos += j->tried;
  for (int i = 0; i < my.people.n; i++) if (my.people.key[i] == j->key) my.stale = 1;
}
static void peopleFrom(People *who, const SceneFace *p, int n) {
  who->n = n; memcpy(who->p, p, (size_t)n * sizeof *p);
  for (int i = 0; i < n; i++) who->key[i] = face_memory_key(p[i].tmdb, p[i].name_str);
}

static void keepLooks(void) {
  int kept = 0;
  if (!my.show || scene_book_faces(my.now.book) < my.now.keptAt + LOOKS_FROM) return;
  my.now.keptAt = scene_book_faces(my.now.book);
  for (int p = 0; p < my.people.n; p++) {
    FaceCode v;
    if (!scene_book_remember(my.now.book, my.known, my.nKnown, my.people.n, p, v)) continue;
    face_memory_put_look(my.show, my.now.film, my.people.key[p], v); kept++;
  }
  if (kept) { printf("[scene] remembers what %d of the people look like for the next episode\n", kept); fflush(stdout); }
}

static void nameAgain(void) {
  if (!my.stale || !my.now.book) return;
  my.stale = 0; my.nKnown = 0;
  for (int p = 0; p < my.people.n; p++) {
    const FaceCard *c = face_memory_card(my.people.key[p]);
    FaceCode look[FACE_LOOKS];
    int n = face_memory_looks(my.show, my.people.key[p], look);
    for (int k = 0; k < c->n; k++) for (int small = 0; small < 2; small++) {
      FaceKnown *f = &my.known[my.nKnown++];
      memcpy(f->v, small ? c->small[k] : c->photo[k], sizeof f->v);
      f->person = (unsigned char)p; f->kind = small ? FACE_PHOTO_SMALL : FACE_PHOTO;
    }
    for (int k = 0; k < n; k++) {
      FaceKnown *f = &my.known[my.nKnown++];
      memcpy(f->v, look[k], sizeof f->v); f->person = (unsigned char)p; f->kind = FACE_LOOK;
    }
  }
  scene_book_name(my.now.book, my.known, my.nKnown, my.people.n);
}

static int badNow(const Learned *f, int i) { return f->bad[i] && !SDL_TICKS_PASSED(SDL_GetTicks(), f->bad[i]); }

// The next picture worth a look: of the ones around the place first, a sheet that is open
// before one that is not, and the nearer the better; what is to come counts as nearer.
// `all` = also the rest of the film. -1 = none.
static int nextPicture(const Learned *f, int here, int back, int ahead, int all) {
  int best = -1, least = 0;
  for (int i = 0; i < f->n; i++) {
    int away = i > here ? i - here : here - i, near = i >= here - back && i <= here + ahead, cost;
    if ((!near && (!all || i % f->every)) || scene_book_looked(f->book, i) || badNow(f, i) || pictureTaken(f, i)) continue;
    cost = (near ? 0 : 100000) + (seekr_reel_open(f->reel, i) ? 0 : near ? 5 : 10000) + (!near && i < here ? 2 * away : away);
    if (best < 0 || cost < least) { best = i; least = cost; }
  }
  return best;
}

static void closeBook(Learned *f) {
  seekr_reel_close(f->reel); scene_book_close(f->book); free(f->bad);
  memset(f, 0, sizeof *f);
}
// Onto the shelf with it, if there is anything new in it.
static void shelve(Learned *f) {
  int whole = 1;
  if (!f->book || f->looked == f->stored) return;
  for (int i = 0; i < f->n && whole; i += f->every) whole = scene_book_looked(f->book, i);
  scene_shelf_put(f->title, f->film, whole, f->book);
  f->stored = f->looked;
}
// The book of these pictures: from the shelf, or a new one. The reel is f's from now on.
static int openBook(Learned *f, SeekrReel *reel) {
  static unsigned ids;
  f->reel = reel; f->title = seekr_reel_title(reel); f->film = seekr_reel_film(reel); f->n = seekr_reel_count(reel); f->id = ++ids;
  { const char *few = getenv("NV_SCENE_PICTURES");        // walks: enough to see that it works
    int most = few && atoi(few) > 0 ? atoi(few) : PICTURES_LEARNED;
    f->every = (f->n + most - 1) / most; }
  if ((f->book = scene_shelf_get(f->film, f->n))) { printf("[scene] %d faces are known from before\n", scene_book_faces(f->book)); fflush(stdout); }
  else f->book = scene_book_open(f->n);
  f->bad = calloc((size_t)f->n, sizeof *f->bad);
  if (f->book && f->bad) return 1;
  closeBook(f);
  return 0;
}

// The pictures of the film that plays. 0 = there are none.
static int openFilm(void) {
  SeekrReel *reel;
  if (my.now.reel && seekr_reel_current(my.now.reel)) { my.bookGen = my.gen; return 1; }
  seekr_reel_close(my.now.reel); my.now.reel = NULL;
  if (!(reel = seekr_reel())) return 0;
  if (my.now.book && seekr_reel_film(reel) == my.now.film) { my.now.reel = reel; my.bookGen = my.gen; return 1; }
  shelve(&my.now); closeBook(&my.now);
  if (my.next.book && seekr_reel_film(reel) == my.next.film) {
    // The one that was learned while the episode before it played.
    seekr_reel_close(my.next.reel);
    my.now = my.next; my.now.reel = reel; memset(&my.next, 0, sizeof my.next);
    printf("[scene] %d faces were learned ahead of time\n", scene_book_faces(my.now.book)); fflush(stdout);
  } else if (!openBook(&my.now, reel)) return 0;
  my.stale = 1; my.busy = 0; my.bookGen = my.gen;
  return 1;
}

// Picture i, cut out for a hand to look at. -1 = no luck with it: choose again.
static int choosePicture(Job *j, Learned *f, int i, int here) {
  int todo = 12;
  // One open sheet at a time: it is large.
  seekr_reel_rest(f == &my.now ? my.next.reel : my.now.reel);
  if (!(j->s = seekr_reel_picture(f->reel, i))) {
    for (int k = 0; k < f->n; k++) if (seekr_reel_together(f->reel, i, k)) { f->bad[k] = SDL_GetTicks() + TRY_AGAIN_MS; if (!f->bad[k]) f->bad[k] = 1; }
    seekr_reel_rest(f->reel);
    return -1;
  }
  // While the sheet is open: the colors of the pictures nearest to the place.
  for (int away = 0; todo > 0 && away < f->n; away++) for (int side = 0; side < 2; side++) {
    int k = side ? here + away : here - away;
    SDL_Surface *t;
    if (k < 0 || k >= f->n || scene_book_has_colors(f->book, k) || !seekr_reel_open(f->reel, k)) continue;
    if (!(t = seekr_reel_picture(f->reel, k))) continue;
    scene_book_colors(f->book, k, t->pixels, t->w, t->h, t->pitch); todo--;
    SDL_FreeSurface(t);
  }
  scene_book_colors(f->book, i, j->s->pixels, j->s->w, j->s->h, j->s->pitch);
  j->kind = DO_PICTURE; j->book = f->id; j->picture = i;
  return 1;
}
// The book may be closed by now, or the next episode's have become this one's.
static void keepPicture(const Job *j) {
  Learned *f = j->book == my.now.id ? &my.now : j->book == my.next.id ? &my.next : NULL;
  my.pictures++;
  if (!f || !f->book) return;
  my.faces += scene_book_add(f->book, j->picture, &j->seen);
  f->looked++;
  if (f == &my.now) my.stale = 1;
}
// Puts away what the hands have done by now. Returns how many things, and in `pause` for how
// long to leave the TV alone: while it plays it has better things to do a third of the time,
// and the next episode is in no hurry at all.
static int collect(int still, Uint32 *pause) {
  int n = 0;
  for (int i = 0; i < HANDS_MOST; i++) {
    Job *j = &job[i];
    int done;
    pthread_mutex_lock(&hands); done = j->taken && j->done; pthread_mutex_unlock(&hands);
    if (!done) continue;
    if (j->kind == DO_PICTURE) { keepPicture(j); SDL_FreeSurface(j->s); } else keepPhotos(j);
    if (j->idle) *pause = j->took < NEXT_REST_MS ? j->took + 1 : NEXT_REST_MS;
    else if (!still) *pause = j->took / 2 < REST_MOST_MS ? j->took / 2 + 1 : REST_MOST_MS;
    my.busy += j->took; my.did++; n++;
    memset(j, 0, sizeof *j);
  }
  return n;
}

// Hands the names to the screen. Whoever was in the last answer comes first, and nobody is
// taken back while the question is the same: a face just sure enough can be just not sure
// enough with a few more to compare it with.
// `last`: nothing more to look at in this scene. `fresh`: scene_book_who. Once the scene has
// been looked at (no longer fresh), the faces of the rest of the film can still tell who
// somebody is; one more face can also join two people for a moment, so such a name waits.
static void tell(unsigned pause, int here, int last, int fresh) {
  int who[PEOPLE_MAX], n, pictures = 0, m = 0, changed;
  SceneFace out[SCENE_CAST_MAX];
  Uint32 asked;
  nameAgain();
  n = scene_book_who(my.now.book, here, fresh, who, PEOPLE_MAX, &pictures);
  for (int p = 0; p < PEOPLE_MAX; p++) {
    int in = 0;
    for (int i = 0; i < n && !in; i++) in = who[i] == p;
    my.held[p] = (unsigned char)(!in ? 0 : fresh ? LATE_PROOF : my.held[p] < LATE_PROOF ? my.held[p] + 1 : LATE_PROOF);
  }
  pthread_mutex_lock(&lock);
  if (pause != want.pause || my.gen != want.gen) { pthread_mutex_unlock(&lock); return; }
  for (int k = 0; k < nFound; k++) {
    int i = 0;
    while (i < n && (who[i] < 0 || strcmp(found[k].name_str, my.people.p[who[i]].name_str))) i++;
    if (i < n) who[i] = -1;
    if (i < n || foundFor == pause) out[m++] = found[k];
  }
  for (int i = 0; i < n && m < SCENE_CAST_MAX; i++) if (who[i] >= 0 && my.held[who[i]] == LATE_PROOF) out[m++] = my.people.p[who[i]];
  changed = m != nFound;
  for (int i = 0; i < m && !changed; i++) changed = strcmp(out[i].name_str, found[i].name_str) != 0;
  memcpy(found, out, (size_t)m * sizeof *out); nFound = m; foundFor = pause; asked = want.asked;
  pthread_mutex_unlock(&lock);
  if (!changed && !last) return;
  printf("[scene] picture %d of %d, %d of them one scene, %d faces so far, %.1f s after the question, in this scene: %d", here, my.now.n, pictures, scene_book_faces(my.now.book), (SDL_GetTicks() - asked) / 1000.0, m);
  for (int i = 0; i < m; i++) printf("%s%s", i ? ", " : " · ", out[i].name_str);
  printf("\n"); fflush(stdout);
}

// What to do next, the most urgent first. `spare`: other hands are free as well. 0 = nothing
// is left to do, -1 = that was nothing, choose again.
static int choose(Job *j, unsigned pause, int still, double pos, int spare) {
  Learned *f = &my.now;
  int here = seekr_reel_at(f->reel, pos), i, first;
  if (here < 0) return 0;
  j->soon = 1;
  first = pause && !scene_book_looked(f->book, here) && !badNow(f, here) && !pictureTaken(f, here);
  // Its sheet may have to come down first: the other hands need not wait for that.
  if (first && spare && !seekr_reel_open(f->reel, here) && choosePerson(j, &my.people, 0)) return 1;
  if (first) return choosePicture(j, f, here, here);
  if (choosePerson(j, &my.people, 0)) return 1;
  i = pause ? nextPicture(f, here, SCENE_BACK, SCENE_AHEAD, 0) : nextPicture(f, here, PLAY_BACK, PLAY_AHEAD, 0);
  if (i >= 0) return choosePicture(j, f, i, here);
  j->soon = 0;
  if (pause && my.told != pause && !soonAtWork()) { my.told = pause; tell(pause, here, still, 1); }
  if (choosePerson(j, &my.people, 1)) return 1;
  return (i = nextPicture(f, here, 0, 0, 1)) < 0 ? 0 : choosePicture(j, f, i, here);
}

// The same for the episode after this one, when there is nothing left to do for this one:
// its faces and the photos of its guests, but no names yet. Those are made when it plays,
// with what its own cast looked like in this one.
static int chooseNext(Job *j) {
  Learned *f = &my.next;
  SeekrAsk *ask;
  unsigned next;
  int i;
  pthread_mutex_lock(&lock);
  next = want.next; ask = want.ask; want.ask = NULL;
  peopleFrom(&my.guests, want.guests, want.nGuests);
  pthread_mutex_unlock(&lock);
  if (!next || (f->title == next && f->done)) { seekr_ask_drop(ask); return 0; }
  if (f->title != next) {
    SeekrReel *reel = NULL;
    shelve(f); closeBook(f);
    if (scene_shelf_whole(next)) { seekr_ask_drop(ask); printf("[scene] the next episode is known already\n"); fflush(stdout); }
    else if ((reel = seekr_reel_ask(ask))) openBook(f, reel);
    f->title = next;
    return -1;
  }
  seekr_ask_drop(ask);
  j->idle = 1;
  if (choosePerson(j, &my.guests, 0)) return 1;
  if (f->book && (i = nextPicture(f, 0, -1, -1, 1)) >= 0) return choosePicture(j, f, i, i);
  if (choosePerson(j, &my.guests, 1)) return 1;
  if (f->book) { printf("[scene] learned the next episode: %d faces in %d pictures\n", scene_book_faces(f->book), f->looked); fflush(stdout); }
  shelve(f); seekr_reel_rest(f->reel);
  f->done = 1;
  return 0;
}

// From where to where the film can play on without anything to do.
static void nothingToDo(unsigned pause, double pos) {
  const Learned *f = &my.now;
  int here = f->reel && f->book ? seekr_reel_at(f->reel, pos) : -1, a = here, b = here, left = 0;
  Uint32 now = SDL_GetTicks(), again = 0;
  if (here >= 0) {
    while (a > 0 && scene_book_looked(f->book, a - 1)) a--;
    while (b < f->n - 1 && scene_book_looked(f->book, b + 1)) b++;
    for (int i = 0; i < f->n; i++) left |= badNow(f, i);
  }
  for (int i = 0; i < my.people.n; i++) { const FaceCard *c = face_memory_card(my.people.key[i]); left |= !(c->main && c->more) && c->tries < TRIES; }
  if (left && !(again = now + TRY_AGAIN_MS)) again = 1;
  rest.from = here < 0 || a == 0 ? -1e9 : seekr_reel_second(f->reel, a);
  rest.to = here < 0 || b == f->n - 1 ? 1e9 : seekr_reel_second(f->reel, b - PLAY_SOON > here ? b - PLAY_SOON : here) + 1;
  rest.list = my.list; rest.pause = pause; rest.again = again;
  rest.next = !f->book ? want.next : my.next.done ? my.next.title : 0;     // under the lock
}

// Until a hand is done, or for a moment: there may be a new question.
static void waitForHands(void) {
  struct timespec t;
  int done = 0;
  clock_gettime(CLOCK_REALTIME, &t);
  if ((t.tv_nsec += 50000000) >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
  pthread_mutex_lock(&hands);
  for (int i = 0; i < HANDS_MOST; i++) done |= job[i].taken && job[i].done;
  if (!done) pthread_cond_timedwait(&handsDone, &hands, &t);
  pthread_mutex_unlock(&hands);
}

static void *work(void *arg) {
  Uint32 began = SDL_GetTicks(), resting = 0, restFor = 0;
  int most = SDL_GetCPUCount() - 1;
  (void)arg;
  most = most < 1 ? 1 : most > HANDS_MOST ? HANDS_MOST : most;
#ifdef __linux__
  setpriority(PRIO_PROCESS, 0, 10);          // of this thread and its hands on Linux: the film and the screen first
#endif
  my.photos = my.faces = my.pictures = my.did = my.atOnce = 0; my.busy = 0;
  for (;;) {
    unsigned pause;
    double pos;
    int on, still, pictures, open, news, tired;
    pthread_mutex_lock(&lock);
    on = want.on; pictures = want.pictures; pause = want.pause; pos = pause ? want.at : want.pos; still = want.still;
    if (on && (my.gen != want.gen || my.list != want.list || my.show != want.show)) {
      if (my.gen != want.gen) my.heard = my.told = 0;
      my.gen = want.gen; my.list = want.list; my.show = want.show;
      peopleFrom(&my.people, want.people, want.nPeople); memset(my.held, 0, sizeof my.held);
      my.stale = 1;
    }
    pthread_mutex_unlock(&lock);
    restFor = 0;
    news = collect(still, &restFor);
    if (restFor) resting = SDL_GetTicks() + restFor;
    open = on && pictures && openFilm();
    // A new question first gets the answer that is there already: the next step takes a while.
    if (open && pause && my.heard != pause) { my.heard = pause; resting = 0; tell(pause, seekr_reel_at(my.now.reel, pos), 0, 1); }
    else if (open && pause && news) tell(pause, seekr_reel_at(my.now.reel, pos), 0, my.told != pause);
    tired = resting && !SDL_TICKS_PASSED(SDL_GetTicks(), resting);
    while (on && !tired && atWork() < (still ? most : 1)) {
      Job *j = job;
      int what;
      while (j->taken) j++;
      memset(j, 0, sizeof *j);
      what = open ? choose(j, pause, still, pos, still && atWork() + 1 < most) : pictures ? 0 : choosePerson(j, &my.people, 0);
      if (!what && open && !atWork()) {
        // This one is done: kept now, not after the next episode as well.
        if (pause) tell(pause, seekr_reel_at(my.now.reel, pos), 0, 1);
        nameAgain(); keepLooks(); face_memory_save(); shelve(&my.now);
        what = chooseNext(j);
      }
      if (what > 0) begin(j);
      if (!what) break;
    }
    if (atWork() > my.atOnce) my.atOnce = atWork();
    if (atWork() || (on && tired)) { waitForHands(); continue; }
    if (my.now.book && my.bookGen == my.gen) { nameAgain(); keepLooks(); }
    face_memory_save(); shelve(&my.now); shelve(&my.next);
    pthread_mutex_lock(&lock);
    if (want.on && (my.gen != want.gen || my.list != want.list || pause != want.pause || pictures != want.pictures)) { pthread_mutex_unlock(&lock); continue; }
    if (on && pictures) nothingToDo(pause, pos);
    if (on) rest.photos = my.list;
    want.working = 0;
    seekr_reel_rest(my.now.reel); seekr_reel_rest(my.next.reel);
    if (my.did) { printf("[scene] learned: %d faces in %d pictures, and %d photos of the cast, %u ms of work in %u, at most %d at once\n", my.faces, my.pictures, my.photos, my.busy, SDL_GetTicks() - began, my.atOnce); fflush(stdout); }
    pthread_mutex_unlock(&lock);
    return NULL;
  }
}
static void startWork(void) {
  pthread_t t;
  int go;
  pthread_mutex_lock(&lock); go = !want.working; want.working = 1; pthread_mutex_unlock(&lock);
  if (!go) return;
  if (!pthread_create(&t, NULL, work, NULL)) pthread_detach(t);
  else { pthread_mutex_lock(&lock); want.working = 0; pthread_mutex_unlock(&lock); }
}

// --- the draw thread --------------------------------------------------------------

int scene_cast_drawn_title(int idx) {
  const CatItem *c = cat_item(idx);
  return c && strcasestr(c->genre_name, "anim") != NULL;      // Animation, Animação, Anime
}

void scene_cast_reset(void) {
  SeekrAsk *ask;
  title.idx = -1; onSince = stillSince = listAt = 0;
  memset(&coming, 0, sizeof coming);
  pthread_mutex_lock(&lock);
  ask = want.ask; want.ask = NULL; want.next = 0; want.nGuests = 0; rest.next = 0;
  want.gen++; want.list++; want.nPeople = want.on = nFound = 0; want.pause = 0;
  want.pictures = 0; rest.from = rest.to = 0; rest.list = rest.pause = rest.photos = 0; rest.again = 0;
  pthread_mutex_unlock(&lock);
  seekr_ask_drop(ask);
}

static int addPerson(SceneFace *list, int n, const char *name, const char *role, const char *photo, long tmdb) {
  if (strncmp(photo, "http", 4) || !name[0]) return n;
  for (int k = 0; k < n; k++) if (!strcmp(list[k].photo, photo) || !strcasecmp(list[k].name_str, name)) return n;
  snprintf(list[n].name_str, sizeof list[n].name_str, "%s", name);
  snprintf(list[n].role, sizeof list[n].role, "%s", role);
  snprintf(list[n].photo, sizeof list[n].photo, "%s", photo);
  list[n].tmdb = tmdb;
  return n + 1;
}
// Who can be in it: the cast, and the guests of the episode. Both arrive when they arrive,
// so the list is made again every second. The title may be written over right now, while its
// episodes load, and a photo is remembered with the name it came with: only a list that is
// the same twice in a row counts. 0 = it was not, look again soon.
static int listPeople(const CatItem *c, int season, int episode2) {
  static Guest guest[GUESTS_MAX];
  static SceneFace list[PEOPLE_MAX], before[PEOPLE_MAX];
  int n = 0, m = season > 0 ? guests_copy(c->imdb, season, episode2, guest, GUESTS_MAX) : 0;
  memset(list, 0, sizeof list);
  for (int i = 0; i < c->nCast; i++) n = addPerson(list, n, c->cast[i].name_str, c->cast[i].role, c->cast[i].photo, c->cast[i].tmdb);
  for (int i = 0; i < m; i++) n = addPerson(list, n, guest[i].name_str, guest[i].role, guest[i].photo, guest[i].tmdb);
  if (memcmp(list, before, sizeof list)) { memcpy(before, list, sizeof list); return 0; }
  pthread_mutex_lock(&lock);
  want.show = season > 0 ? face_memory_key(0, c->imdb) : 0;
  if (n != want.nPeople || memcmp(list, want.people, sizeof list)) { memcpy(want.people, list, sizeof list); want.nPeople = n; want.list++; }
  pthread_mutex_unlock(&lock);
  return 1;
}
// The episode after this one: a question for Seekr, once, and who is a guest in it.
static void listNext(const CatItem *c) {
  static Guest guest[GUESTS_MAX];
  static SceneFace list[GUESTS_MAX];
  const char *id = cat_id_source(c);
  unsigned next = coming.season > 0 ? seekr_title(id, coming.season, coming.episode2) : 0;
  int n = 0, m;
  if (next != coming.title) {
    SeekrAsk *ask = next ? seekr_ask(id, c->imdbSource[0] ? 0 : c->tmdb, coming.season, coming.episode2, coming.dur) : NULL, *old;
    coming.title = next;
    pthread_mutex_lock(&lock); old = want.ask; want.ask = ask; want.next = ask ? next : 0; want.nGuests = 0; pthread_mutex_unlock(&lock);
    seekr_ask_drop(old);
    if (ask) guests_request(c->imdb, c->tmdb, coming.season, coming.episode2);
  }
  if (!next) return;
  m = guests_copy(c->imdb, coming.season, coming.episode2, guest, GUESTS_MAX);
  memset(list, 0, sizeof list);
  for (int i = 0; i < m; i++) n = addPerson(list, n, guest[i].name_str, guest[i].role, guest[i].photo, guest[i].tmdb);
  pthread_mutex_lock(&lock); memcpy(want.guests, list, sizeof list); want.nGuests = n; pthread_mutex_unlock(&lock);
}
void scene_cast_next(int season, int episode2, double dur) { coming.season = season; coming.episode2 = episode2; coming.dur = dur; }

void scene_cast_step(Uint32 now, int on, int still, int asked, int idx, int season, int episode2, double pos) {
  int due, pictures;
  if (idx != title.idx || season != title.season || episode2 != title.episode2) {
    scene_cast_reset();
    title.idx = idx; title.season = season; title.episode2 = episode2;
  }
  if (!on || !settings_scene_cast() || !seekr_may_have_pictures() ||
      scene_cast_drawn_title(idx) || !faces_ready()) {
    pthread_mutex_lock(&lock); if (want.on) { want.on = 0; want.pause = 0; nFound = 0; } pthread_mutex_unlock(&lock);
    onSince = stillSince = 0;
    return;
  }
  pictures = seekr_has_pictures();
  if (!pictures) onSince = 0; else if (!onSince) onSince = now ? now : 1;
  if (!listAt || now - listAt >= 1000) {
    const CatItem *c = cat_item(idx);
    int same = !c || listPeople(c, season, episode2);
    if (c) listNext(c);
    listAt = same ? now : now - 900;
    if (!listAt) listAt = 1;
  }
  // On its way: what the cast looks like can be learned already.
  if (!pictures) {
    pthread_mutex_lock(&lock);
    want.on = 1; want.pictures = want.still = 0; want.pause = 0;
    due = want.nPeople > 0 && rest.photos != want.list;
    pthread_mutex_unlock(&lock);
    stillSince = 0;
    if (due) startWork();
    return;
  }
  if (!still && !asked) stillSince = 0; else if (!stillSince) stillSince = now ? now : 1;
  pthread_mutex_lock(&lock);
  want.on = 1; want.pos = pos; want.still = still;
  if (!stillSince) want.pause = 0;            // nobody asks: what was found waits for the next time
  else if (now - stillSince >= LOOK_AFTER_MS && (!want.pause || fabs(pos - want.at) > (still ? 1 : 4))) {
    if (!++pauses) pauses = 1;
    if (fabs(pos - want.at) > SAME_PLACE) nFound = 0;
    want.pause = pauses; want.at = pos; want.asked = now;
  }
  want.pictures = want.pause || now - onSince >= LEARN_AFTER_MS;
  if (!want.pictures) due = want.nPeople > 0 && rest.photos != want.list;
  else due = (want.pause && want.pause != rest.pause) || pos < rest.from || pos > rest.to || rest.list != want.list || (want.next && want.next != rest.next) || (rest.again && SDL_TICKS_PASSED(now, rest.again));
  pthread_mutex_unlock(&lock);
  if (due) startWork();
}

int scene_cast_found(SceneFace out[SCENE_CAST_MAX]) {
  int n;
  pthread_mutex_lock(&lock);
  n = want.pause ? nFound : 0; memcpy(out, found, (size_t)n * sizeof *out);
  pthread_mutex_unlock(&lock);
  return n;
}
