// Does logging out really erase the previous user?
//
// The defect: session_quit() erased only the token. This test builds a truly
// logged-in user state (session, addons from the account, active profile
// saved, progress on disk), logs out, and checks item by item. Compiling proves
// nothing here — the defect was precisely missing code, which compiles
// perfectly.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "data.h"
#include "cloud.h"
#include "session.h"
#include "profiles.h"
#include "sync.h"
#include "addons.h"
#include "trakt.h"
#include "js.h"

static int failures;
static void check(const char *o_that, int ok, const char *detail) {
  printf("  %-42s %s%s%s\n", o_that, ok ? "ok" : "FALHOU",
         detail && *detail ? "  " : "", detail ? detail : "");
  if (!ok) failures++;
}
static int exists(const char *name_str) {
  char *b = data_read(name_str);
  int e = b != NULL;
  free(b);
  return e;
}

int main(void) {
  char *r, access_[3000] = {0}, renew[3000] = {0}, fpath[6400];
  int st = 0, i;

  data_start(getenv("NUVIO_DADOS"));
  if (!cloud_configure(NULL)) return 2;
  r = cloud_post("/auth/v1/signup", "{\"data\":{\"tv_client\":\"webos\"}}", NULL, &st);
  if (!r || st >= 300) { printf("anonymous session failed\n"); return 3; }
  js_text(r, r + strlen(r), "access_token", access_, sizeof access_);
  js_text(r, r + strlen(r), "refresh_token", renew, sizeof renew);
  free(r);
  snprintf(fpath, sizeof fpath, "%s\n%s\n0\n", access_, renew);
  data_write("sessao.txt", fpath);
  session_start();

  // State of "user using the app": sync brings addons, they pick a profile and
  // watch something.
  sync_start();
  for (i = 0; i < 60 && sync_state() == SYNC_RUNNING; i++) usleep(500000);
  sync_step(1000);
  profiles_set_active(3);
  trakt_set("token-de-quem-estava-logado", "cliente-do-app");
  data_write("progresso.txt", "tt0111161\t1200\t8520\n");

  printf("\nANTES de sair:\n");
  printf("  addons=%d  trakt=%d  active profile=%d  perfil.txt=%d  progresso.txt=%d\n",
         addons_n(), trakt_active(), profiles_active(),
         exists("perfil.txt"), exists("progresso.txt"));
  if (addons_n() == 0)
    printf("  WARNING: the test account came without an addon; the addons item proves nothing\n");

  session_quit();
  sync_forget_user();

  printf("\nDEPOIS de sair:\n");
  check("session ended",              !session_logged_in(), "");
  check("sessao.txt deleted",            !exists("sessao.txt"), "");
  check("lista de addons vazia",         addons_n() == 0, "");
  check("Trakt desligado",               !trakt_active(), "");
  check("no profile in memory",      profiles_n() == 0, "");
  check("active profile back to 1",    profiles_active() == 1, "");
  check("perfil.txt deleted",            !exists("perfil.txt"), "");
  check("progresso.txt apagado",         !exists("progresso.txt"), "");
  check("account owner forgotten",       profiles_owner()[0] == 0, "");
  // The catalog cache keeps the home assembled for the account that left, and
  // inside it each row's `base` — which on Xperience carries a JWT in the path.
  // Logging out must take the file off the device, not just refuse it on the
  // next read.
  check("cache do catalogo apagado",     !exists("catalogo-rede.bin"), "");

  // The next cycle must NOT reapply what was left in the thread's mailbox.
  sync_step(2000);
  check("sync_step doesn't revive addons", addons_n() == 0, "");

  printf("\n%s\n", failures ? "HAS FAILURES" : "TUDO APAGADO");
  return failures ? 1 : 0;
}
