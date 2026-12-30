// See tests/film_out.sh.
#include "film_pretend.h"

// --- what the film tells ---
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char said[200000];
static size_t nSaid;
static double at;
static int original[8], aside[8];
static void tell(const char *json, unsigned who) {
  const char *p = strstr(json, "\"currentTime\":");
  (void)who;
  pthread_mutex_lock(&lock);
  if (p) at = atof(p + 14) / 1000;
  else if (!strstr(json, "bufferRange") && nSaid + strlen(json) + 2 < sizeof said) nSaid += (size_t)sprintf(said + nSaid, "%s\n", json);
  if (strstr(json, "sourceInfo")) for (int i = 0; i < 8 && film_audio_track(i); i++) { original[i] = film_audio_track(i)->original; aside[i] = film_audio_track(i)->commentary; }
  pthread_mutex_unlock(&lock);
}
static int count(const char *what) {
  int n = 0;
  pthread_mutex_lock(&lock);
  for (const char *p = said; (p = strstr(p, what)); p++) n++;
  pthread_mutex_unlock(&lock);
  return n;
}
static double now(void) { double r; pthread_mutex_lock(&lock); r = at; pthread_mutex_unlock(&lock); return r; }
static int waitSaid(const char *what, int times, int ms) {
  for (int t = 0; t < ms; t += 5) { if (count(what) >= times) return 1; usleep(5000); }
  return 0;
}
static int waitState(int state, int ms) {
  for (int t = 0; t < ms; t += 5) { if (film_state() == state) return 1; usleep(5000); }
  return 0;
}
static int waitAt(double s, int ms) {
  for (int t = 0; t < ms; t += 5) { if (now() >= s) return 1; usleep(5000); }
  return 0;
}
static int waitGone(int ms) {
  for (int t = 0; t < ms; t += 5) { if (film_gone()) return 1; usleep(5000); }
  return 0;
}
static void forget(void) {
  memset(pl, 0, sizeof *pl);
  pl->film = 1; pl->room = 3000000;
  screen->n = 0; nHeard = 0; registers = unregisters = 0; attribute[0] = 0;
  pthread_mutex_lock(&lock); nSaid = 0; said[0] = 0; at = -1; pthread_mutex_unlock(&lock);
}
static void order(const char *file) {
  char url[600];
  FilmOrder o = { url, NULL, "_Window_Id_7", tell, 5 };
  snprintf(url, sizeof url, "%s/%s", base, file);
  film_start(&o);
}
static void start(const char *file) {
  film_stop(); waitGone(5000);
  forget();
  order(file);
}

// --- what the film is, read by ourselves ---
static void learn(const char *file) {
  char url[600], why[80];
  FilmSrc *src;
  FilmMkv m;
  FilmPiece p;
  FilmNal nal;
  int r;
  snprintf(url, sizeof url, "%s/%s", base, file);
  src = src_open(url, NULL, 64u << 20);
  if (!fm_open(&m, src, NULL, NULL, why, sizeof why)) { printf("cannot read %s: %s\n", file, why); exit(1); }
  nal_open(&nal, 1, m.t[0].priv, m.t[0].nPriv);
  nal.toOne = m.t[0].dvProfile == 7;
  nPictures = nUnits = nFrames = 0;
  fm_want(&m, ~0ull); fm_seek(&m, 0);
  while ((r = fm_next(&m, &p)) >= 0) {
    if (!r) { src_wait(src, 50); continue; }
    if (!p.track) {
      const uint8_t *made;
      const size_t n = nal_make(&nal, p.data, p.n, p.key, &made);
      pictures[nPictures++] = (Know){ pretend_hash(made, n), p.ns };
    } else if (!strcmp(m.t[p.track].codec, "A_TRUEHD")) units[nUnits++] = (Know){ pretend_hash(p.data, p.n < 200 ? p.n : 200), p.ns };
    else frames[nFrames++] = (Know){ pretend_hash(p.data, p.n), p.ns };
  }
  nal_close(&nal); fm_close(&m); src_close(src);
}

// The pictures shown from entry `from` on: each once, none left out, due at its time. (They
// arrive as they are decoded; putting them in order is the TV's work.) Returns how many;
// `*first` is the moment of the film the first one is from, `*worst` how far one was off, ms.
typedef struct { gint64 is, at; } Pair;
static int byTime(const void *a, const void *b) { const gint64 x = ((const Pair *)a)->is, y = ((const Pair *)b)->is; return x < y ? -1 : x > y; }
static int shown(int from, double *first, double *worst) {
  static Pair p[20000];
  int n = 0;
  *worst = 0; *first = -1;
  for (int i = from; i < screen->n; i++) {
    const Shown *e = &screen->e[i];
    if (e->sound) continue;
    p[n] = (Pair){ know(pictures, nPictures, e->hash), (gint64)e->at };
    if (p[n++].is < 0) { printf("        a picture that is not in the film (%d)\n", i); return -1; }
  }
  qsort(p, (size_t)n, sizeof p[0], byTime);
  while (n > 4 && p[n - 1].is - p[n - 5].is > 180000000) n--;       // the last few are still on their way
  for (int i = 1; i < n; i++) {
    const double step = (double)(p[i].is - p[i - 1].is) / 1e6, took = (double)(p[i].at - p[i - 1].at) / 1e6;
    if (step < 40 || step > 44) { printf("        from %.3f to %.3f s (%d of %d)\n", (double)p[i - 1].is / 1e9, (double)p[i].is / 1e9, i, n); return -1; }
    if (fabs(took - step) > *worst) *worst = fabs(took - step);
  }
  if (n) *first = (double)p[0].is / 1e9;
  return n;
}
// How far the TrueHD that was heard is from the picture on the clock both have, at most, in
// ms. Both sinks show a buffer at its time after the same base, so the times compare.
static double apart(int from, int *n) {
  double most = 0;
  *n = 0;
  for (int i = from; i < nHeard; i++) {
    gint64 best = -1, is = 0;
    if (ears[i].content < 0 || ears[i].mute) continue;
    for (int k = 0; k < screen->n; k++) {
      const Shown *e = &screen->e[k];
      if (e->sound) continue;
      if (llabs((gint64)e->at - ears[i].at) < 60000000 && (best < 0 || llabs((gint64)e->at - ears[i].at) < best)) { best = llabs((gint64)e->at - ears[i].at); is = know(pictures, nPictures, e->hash) - (gint64)e->at; }
    }
    if (best < 0) continue;
    const double off = (double)(ears[i].content - ears[i].at - is) / 1e6;
    if (fabs(off) > fabs(most)) most = off;
    ++*n;
  }
  return most;
}
static double soundApart(int from, int *n) {   // the same of what LG's player played
  double most = 0;
  *n = 0;
  for (int i = from; i < screen->n; i++) {
    const Shown *e = &screen->e[i], *p = NULL;
    if (!e->sound) continue;
    for (int k = i; k >= from && !p; k--) if (!screen->e[k].sound) p = &screen->e[k];
    const gint64 is = know(frames, nFrames, e->hash);
    if (is < 0) { printf("        a sound that is not in the film\n"); return 1e9; }
    if (!p) continue;
    const double off = (double)((is - (gint64)e->pts) - (know(pictures, nPictures, p->hash) - (gint64)p->pts)) / 1e6;
    if (fabs(off) > fabs(most)) most = off;
    ++*n;
  }
  return most;
}
static int brackets(void) {
  int open = 0;
  for (const char *p = pl->payload; *p; p++) open += (*p == '{' || *p == '[') - (*p == '}' || *p == ']');
  return !open;
}

int main(int argc, char **argv) {
  double first, worst, off;
  int n, k, mark, ear;
  if (argc < 4 || !pretend_begin(argv[1], argv[2])) return 1;
  const char *only = argv[3];
#define PART(name) if (!only[0] || !strcmp(only, name))

  PART("truehd") {
    puts("two-layer Dolby Vision with TrueHD, to a soundbar");
    learn("whole.mkv");
    start("whole.mkv");
    OK(waitState(FILM_READY, 5000), "read");
    OK(count("sourceInfo") == 1 && count("\"codec\":\"truehd\",\"channels\":6,\"immersive\":\"none\"") == 1 && count("\"codec\":\"eac3\"") == 1 && count("\"codec\":\"flac\"") == 1, "all its sound was told");
    OK(count("\"mediaId\":\"film-") == 1 && count("\"width\":320") == 1 && count("\"duration\":30") >= 1, "and what it is");
    OK(film_audio_lg(0) == -1 && film_audio_lg(1) == 0 && film_audio_lg(3) == 2, "LG's player leaves the TrueHD out of its list");
    usleep(200000);
    OK(!pl->loads, "it waits for the word");
    film_play(); film_go();
    OK(waitSaid("\"playing\"", 1, 8000), "playing");
    OK(film_place_due() && !film_place_due(), "the window wants its place, once");
    OK(pl->loads == 1 && brackets() && strstr(pl->payload, "\"windowId\":\"_Window_Id_7\"") && strstr(pl->payload, "\"needAudio\":false") && strstr(pl->payload, "\"profileId\":8,") && strstr(pl->payload, "\"videoFpsValue\":24000,\"videoFpsScale\":1001"), "what LG's player is told");
    OK(strstr(attribute, "\"codec\":\"truehd\"") != NULL, "and the soundbar");
    OK(waitAt(3, 6000), "it moves");
    n = shown(0, &first, &worst);
    OK(n > 60 && first == 0, "every picture once and in order, from the first (%d)", n);
    OK(worst < 2, "at its time (%.1f ms off at most)", worst);
    off = apart(0, &k);
    OK(k > 10 && fabs(off) < 3, "the sound is with the picture (%d heard, %.1f ms off at most)", k, off);
    OK(waitSaid("DolbyVision", 1, 4000), "the TV says Dolby Vision");
    OK(noteNow() == 0, "no note is left");

    puts("a pause");
    film_pause();
    OK(waitSaid("\"paused\"", 1, 1000), "paused");
    usleep(150000); mark = screen->n; ear = nHeard; usleep(1500000);
    OK(screen->n - mark <= 1 && nHeard - ear <= 1, "both stand still (%d, %d)", screen->n - mark, nHeard - ear);
    film_play();
    usleep(1500000);
    OK(shown(0, &first, &worst) > 0 && screen->n > mark + 20, "on it goes, nothing lost");
    off = apart(ear, &k);
    OK(k > 5 && fabs(off) < 3, "still together (%d heard, %.1f ms off at most)", k, off);

    puts("jumps");
    mark = screen->n; ear = nHeard;
    film_seek(20.5);
    OK(film_at() == 20.5, "it is going to where it was sent");
    OK(waitSaid("seekDone", 1, 5000), "arrived");
    OK(pl->seeks == 1 && pl->loads == 1, "in place");
    usleep(2000000);
    while (mark < screen->n && know(pictures, nPictures, screen->e[mark].hash) < 15000000000ll) mark++;      // what was on its way
    n = shown(mark, &first, &worst);
    OK(n > 30 && first > 18 && first <= 20.5, "from the keyframe before it (%.2f s, %d pictures)", first, n);
    off = apart(ear + 2, &k);
    OK(k > 5 && fabs(off) < 3, "with its sound (%d heard, %.1f ms off at most)", k, off);
    OK(now() > 20 && now() < 25, "and the clock says so (%.1f)", now());
    film_seek(4); usleep(40000); film_seek(9); usleep(20000); film_seek(6.2);
    OK(waitSaid("seekDone", 2, 6000), "three at once end at the last");
    mark = screen->n; usleep(1500000);
    n = shown(mark, &first, &worst);
    OK(n > 25 && now() > 4 && now() < 9, "it plays there (%.1f)", now());
    ear = nHeard; usleep(700000); off = apart(ear, &k);
    OK(k > 3 && fabs(off) < 3, "with its sound (%d heard, %.1f ms off at most)", k, off);
    { const double before = now();
      film_seek(before + 1.6);
      OK(waitSaid("seekDone", 3, 5000) && film_at() > before, "a short step forward does not end up behind (%.1f to %.1f)", before, film_at()); }

    puts("a jump while it is paused");
    film_pause(); usleep(200000);
    n = pl->plays;
    film_seek(12);
    OK(waitSaid("seekDone", 4, 5000), "arrived");
    usleep(500000);
    OK(pl->plays == n && now() > 9.9 && now() <= 12.05, "and stays paused (%.1f)", now());
    film_play(); usleep(1500000);
    OK(now() > 10.5, "until play (%.1f)", now());

    puts("another sound: LG's player takes it, loaded anew");
    { const double before = now();
      mark = screen->n;
      film_audio(2);
      OK(waitSaid("bufferingEnd", 1, 9000), "it goes on");
      OK(pl->loads == 2 && pl->unloads == 1 && strstr(pl->payload, "\"audio\":\"AC3 PLUS\"") && strstr(pl->payload, "\"ac3PlusInfo\":{\"channels\":6,\"frequency\":48}") && !strstr(pl->payload, "needAudio") && brackets(), "told what it is");
      OK(registers == 1 && unregisters == 1, "the TrueHD said goodbye");
      usleep(2500000);
      OK(film_audio_now() == 2 && now() > before - 2.5 && now() < before + 5, "at the same place (%.1f, was %.1f)", now(), before); }
    while (mark < screen->n && !screen->e[mark].sound) mark++;
    off = soundApart(mark, &k);
    OK(k > 20 && fabs(off) < 1.5, "together (%d heard, %.1f ms off at most)", k, off);
    mark = screen->n; n = pl->seeks;
    film_seek(3);
    OK(waitSaid("seekDone", 5, 5000) && pl->seeks == n + 1, "a jump with that sound");
    usleep(1200000);
    for (k = screen->n - 1; k > mark && know(pictures, nPictures, screen->e[k].hash) < 8000000000ll; k--) {}
    off = soundApart(k + 1, &k);
    OK(k > 10 && fabs(off) < 1.5, "still together (%d heard, %.1f ms off at most)", k, off);

    puts("the end");
    film_seek(27.9);
    OK(waitSaid("endOfStream", 1, 9000), "it says so");
    OK(pl->eos == 1 && film_state() == FILM_ON, "after the last picture");
    { double last = 0; for (int i = 0; i < screen->n; i++) if (!screen->e[i].sound) last = (double)know(pictures, nPictures, screen->e[i].hash) / 1e9;
      OK(last > 29.9, "which was shown (%.2f s)", last); }
    film_seek(2);
    OK(waitSaid("seekDone", 7, 9000), "and back into the film from there");
    usleep(700000);
    OK(now() > 0 && now() < 5, "it plays (%.1f)", now());
    n = pl->fed;
    film_stop();
    OK(film_state() == FILM_OFF && waitGone(5000), "stopped");
    OK(pl->unloads == pl->loads && pl->made == pl->unmade && !pl->afterUnload && !pl->wrongTime, "all of it given back");
  }

  PART("resume") {
    puts("from the middle, with another sound, held back");
    learn("whole.mkv");
    start("whole.mkv");
    OK(waitState(FILM_READY, 5000), "read");
    film_seek(14.2); film_audio(1); film_go();
    OK(waitSaid("loadCompleted", 1, 6000), "loaded");
    usleep(600000);
    OK(pl->loads == 1 && !pl->plays && !pl->seeks && strstr(pl->payload, "\"audio\":\"AC3\""), "there at once, and it waits");
    OK(film_at() > 12 && film_at() <= 14.2, "at its place (%.2f)", film_at());
    film_play();
    OK(waitAt(14.5, 5000), "play");
    n = shown(1, &first, &worst);
    OK(n > 5 && first > 12 && first < 14.3, "from there (%.2f s)", first);
    off = soundApart(0, &k);
    OK(k > 10 && fabs(off) < 1.5, "together (%d heard, %.1f ms off at most)", k, off);
    film_seek(1);
    OK(waitSaid("seekDone", 2, 5000), "back to before where it began");
    usleep(500000);
    OK(now() < 4 && now() >= 0, "it plays there (%.1f)", now());
    order("whole.mkv");                 // while the one before still plays
    OK(waitState(FILM_READY, 9000) && pl->unloads == 1, "another film right behind it");
    film_stop(); waitGone(5000);
  }

  PART("switch") {
    puts("the soundbar does not switch");
    learn("whole.mkv");
    switches = 0;
    start("whole.mkv");
    waitState(FILM_READY, 5000); film_play(); film_go();
    OK(waitSaid("\"playing\"", 1, 9000) && film_audio_now() == 0, "after some seconds the film plays all the same, silent");
    OK(waitSaid("\"playing\"", 2, 9000) && count("bufferingStart") == 1 && count("bufferingEnd") == 1, "then it stops shortly");
    OK(film_audio_now() == 1 && pl->loads == 2 && strstr(pl->payload, "\"audio\":\"AC3\""), "with the other English sound");
    OK(count("\"track\":1,\"codec-name\":\"ac3\"") == 1, "and says which");
    usleep(1500000);
    off = soundApart(0, &k);
    OK(k > 10 && fabs(off) < 1.5, "together (%d heard, %.1f ms off at most)", k, off);
    start("whole.mkv");
    OK(waitState(FILM_READY, 5000) && !strstr(said, "truehd"), "the next film does not try again");
    film_stop(); waitGone(5000);
    switches = 1;
  }

  PART("notours") {
    puts("what is not for us");
    start("plain.mkv");
    OK(waitState(FILM_NOT_OURS, 5000) && !nSaid, "neither Dolby Vision nor TrueHD: nothing was told");
    speakers = 1;
    start("thd.mkv");
    OK(waitState(FILM_NOT_OURS, 5000) && !nSaid, "TrueHD, and the TV's own speakers");
    start("whole.mkv");
    OK(waitState(FILM_READY, 5000) && !strstr(said, "truehd") && film_audio_lg(0) == 0, "with Dolby Vision it is, without the TrueHD");
    speakers = 0;
    start("thd.mkv");
    OK(waitState(FILM_READY, 5000), "TrueHD and a soundbar");
    film_play(); film_go();
    OK(waitSaid("\"playing\"", 1, 8000) && !strstr(pl->payload, "DolbyHdrInfo"), "it plays, in HDR10");
    start("thd.mkv");
    waitState(FILM_READY, 5000); film_audio(1); film_go();
    OK(waitState(FILM_BROKEN, 5000) && film_audio_lg(film_audio_now()) == 0, "with its other sound it is LG's again");
    start("whole.mkv");
    waitState(FILM_READY, 5000); film_play(); film_go(); waitSaid("\"playing\"", 1, 8000);
    film_audio(3);
    OK(waitState(FILM_BROKEN, 5000) && film_audio_now() == 3, "FLAC is for LG's player");
    start("nothing.mkv");
    OK(waitState(FILM_NOT_OURS, 5000) && !nSaid, "no such film");
    film_stop(); waitGone(5000);
  }

  PART("trouble") {
    puts("LG's player refuses");
    learn("whole.mkv");
    start("whole.mkv"); pl->fails = 1;
    waitState(FILM_READY, 5000); film_play(); film_seek(10); film_go();
    OK(waitState(FILM_BROKEN, 6000) && film_at() > 7.9 && film_at() <= 10, "back to LG's film player, at its place (%.1f)", film_at());
    waitGone(5000);
    OK(noteNow() == 0, "the app did not close: no note");
    OK(pl->loads == 2, "after a second try");
    puts("the decoder is not free yet");
    start("whole.mkv"); pl->busy = 1;
    waitState(FILM_READY, 5000); film_play(); film_seek(10); film_go();
    OK(waitState(FILM_ON, 9000) && pl->loads == 2 && pl->unmade == 1, "the second try has it");
    OK(waitAt(10, 6000), "and it plays there");
    puts("a jump is refused");
    start("whole.mkv");
    waitState(FILM_READY, 5000); film_play(); film_go(); waitAt(1, 9000);
    pl->refuseSeeks = 1;
    film_seek(15);
    OK(waitSaid("seekDone", 1, 9000) && pl->loads == 2, "loaded anew instead");
    usleep(500000);
    OK(now() > 13 && now() < 17, "there (%.1f)", now());
    puts("it stops moving");
    pl->freeze = 1;
    for (n = 0; n < 1600 && pl->loads < 3; n++) usleep(5000);
    OK(pl->loads == 3, "loaded anew once");
    OK(waitState(FILM_BROKEN, 12000), "then it is LG's film player's turn");
    film_stop(); waitGone(5000);
    puts("the source stalls, and then fails");
    learn("whole.mkv");
    start("stall/whole.mkv");
    OK(waitState(FILM_READY, 9000), "read");
    film_play(); film_go();
    OK(waitSaid("bufferingStart", 1, 25000), "it waits for more");
    OK(waitSaid("bufferingEnd", 1, 20000), "and goes on");
    n = shown(0, &first, &worst);
    OK(n > 0, "with nothing missing (%d)", n);
    film_stop(); waitGone(5000);
    { char cmd[700];
      snprintf(cmd, sizeof cmd, "curl -s --noproxy 127.0.0.1 %s/zerar > /dev/null", base);
      if (system(cmd)) puts("no curl"); }
    start("falha4a9999/whole.mkv");
    waitState(FILM_READY, 9000); film_play(); film_go(); waitAt(1, 9000);
    film_seek(26);
    OK(waitState(FILM_BROKEN, 60000) && film_at() > 25 && film_at() <= 26 && now() > 1, "a source that is gone is told, with the place (%.1f)", film_at());
    film_stop(); waitGone(5000);
  }
  if (!strcmp(only, "note")) {           // each in a program of its own: the note is read once
    const int was = noteNow();
    OK(canNow() == (was < 2) && noteNow() == was, "after %d: %s", was, was < 2 ? "one more try" : "it stays off");
    if (was == 2) { OK(film_cut_short(), "and says why"); film_again(); OK(canNow() && !noteNow(), "until it is asked for again"); }
  }
  puts(faults ? "FAILED" : "PASS");
  return faults;
}
