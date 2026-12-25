// The copy of the person's setup (backup.c): the TV deletes the app, it is installed again
// and somebody signs in.
#include "backup.h"
#include "data.h"
#include "seal.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *user = "";
const char *session_user(void) { return user; }

static char base[200], home[300], place[300];
static void sh(const char *what) { char c[900]; snprintf(c, sizeof c, "cd '%s' && %s", base, what); assert(!system(c)); }
static void ended(void) { for (int i = 0; i < 500 && backup_busy(); i++) usleep(10000); assert(!backup_busy()); backup_wait(); }
// Half a minute goes by, twice: a change is copied once it has settled.
static Uint32 clock_;
static void minute(void) { for (int i = 0; i < 2; i++) { clock_ += 60000u; backup_step(SDL_GetTicks() + clock_); ended(); } }
static void fresh(void) { sh("rm -rf home && mkdir home"); data_start(NULL); }   // the TV deleted everything
static int is(const char *name, const char *want) {
  char *t = data_read(name);
  int r = want ? t && !strcmp(t, want) : !t;
  free(t); return r;
}
static int copies(void) {
  DIR *d = opendir(place); struct dirent *e; int n = 0;
  if (!d) return 0;
  while ((e = readdir(d))) n += e->d_name[0] != '.';
  closedir(d); return n;
}
static int holds(const char *word) {
  char c[900];
  snprintf(c, sizeof c, "grep -raq -- '%s' '%s'", word, place);
  return !system(c);
}

int main(int argc, char **argv) {
  char p[400];
  // One name per argument: 0 when it is part of the copy (tests/backup.sh asks).
  if (argc == 3 && !strcmp(argv[1], "keeps")) return !backup_keeps(argv[2]);
  assert(argc == 2);
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(home, sizeof home, "%s/home", base);
  snprintf(place, sizeof place, "%s/tv/roroflix", base);
  sh("mkdir -p home tv");
  setenv("NUVIO_DADOS", home, 1);
  snprintf(p, sizeof p, "%s/tv", base); setenv("NV_BACKUP_DIR", p, 1);

  // Nobody signed in: nothing is copied, whatever happens.
  data_start(NULL); data_write("ajustes.txt", "a 1\n");
  backup_start(); minute(); backup_now(); ended();
  assert(!copies() && backup_state() == BACKUP_ABSENT);

  // Signed in: the setup is copied by itself, sealed, and only the setup.
  user = "11111111-aaaa-bbbb-cccc-222222222222";
  data_write("trakt-p1.txt", "access\tsecret-of-trakt\n");
  data_write("fila-p2.txt", "tt1\n\ntt2\n");
  data_write("salvos.txt", "");
  data_write("sessao.txt", "the session"); data_write("watch-progress-v3.json", "{}");
  backup_start(); assert(backup_state() == BACKUP_WAITING);
  minute();
  assert(backup_state() == BACKUP_TV && copies() == 1);
  assert(!holds("secret-of-trakt") && !holds("ajustes") && !holds("11111111"));
  { DIR *d = opendir(place); struct dirent *e; char n[17];
    seal_name(user, n);
    while ((e = readdir(d))) if (e->d_name[0] != '.') assert(!strncmp(e->d_name, n, 16));
    closedir(d); }

  // Nothing changed: the file is left alone. A change: a new copy, and the one before stays.
  { struct stat a, b; char n[17]; seal_name(user, n);
    snprintf(p, sizeof p, "%s/%s.copy", place, n);
    assert(!stat(p, &a)); minute(); assert(!stat(p, &b) && a.st_ino == b.st_ino && copies() == 1);
    // ... not at the next start either.
    backup_start(); minute(); assert(!stat(p, &b) && a.st_ino == b.st_ino && backup_state() == BACKUP_TV);
    usleep(20000); data_write("ajustes.txt", "a 2\n"); minute();
    assert(!stat(p, &b) && a.st_ino != b.st_ino && copies() == 2); }

  // The app was deleted and is here again. Another account gets nothing of it ...
  fresh(); user = "99999999-aaaa-bbbb-cccc-222222222222";
  assert(!backup_restore() && !backup_came_back() && is("trakt-p1.txt", NULL));
  // ... the person themselves gets everything back, over what a new installation wrote.
  fresh(); user = "11111111-aaaa-bbbb-cccc-222222222222"; data_write("ajustes.txt", "a 0\n");
  assert(backup_restore() == 4 && backup_came_back());
  assert(is("ajustes.txt", "a 2\n") && is("trakt-p1.txt", "access\tsecret-of-trakt\n") && is("fila-p2.txt", "tt1\n\ntt2\n") && is("salvos.txt", ""));
  assert(is("sessao.txt", NULL) && is("watch-progress-v3.json", NULL));
  // Signing in again on the same installation doesn't undo what was changed since.
  data_write("ajustes.txt", "a 3\n"); assert(!backup_restore() && is("ajustes.txt", "a 3\n"));
  minute();

  // The newest copy was cut short by the power going: the one before it opens.
  { char n[17]; seal_name(user, n); snprintf(p, sizeof p, "%s/%s.copy", place, n); assert(!truncate(p, 60)); }
  fresh(); assert(backup_restore() == 4 && is("ajustes.txt", "a 2\n"));

  // A file nobody asked for never leaves the folder: not from a name with a path in it.
  assert(!backup_keeps("../ajustes.txt") && !backup_keeps("sessao.txt") && !backup_keeps("") && !backup_keeps(NULL));

  // Signing out takes the copy along.
  minute(); assert(copies());
  backup_forget(); user = "";
  assert(!copies() && backup_state() == BACKUP_ABSENT && access(place, F_OK));
  minute(); assert(!copies());

  // A TV that refuses the folder: said as it is, and nothing breaks.
  user = "11111111-aaaa-bbbb-cccc-222222222222";
  setenv("NV_BACKUP_DIR", "/proc/nothing", 1);
  backup_start(); minute(); assert(backup_state() == BACKUP_NOWHERE);
  puts("backup: ok");
  return 0;
}
