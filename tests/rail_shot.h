// THE RAIL IN THE CAPTURES (26/09, "when the sidebar is in pinned mode it cuts
// the interface"). The *_shot.c files draw ONLY the screen; in the app the rail
// is drawn on top of it in app.c, and it was exactly this overlap that no
// capture showed. With NUVIO_RAIL defined the test turns on the requested mode
// and paints the menu on top, as the app does:
//
//   NUVIO_RAIL=fixa       collapseSidebar Fixa, modern bar off
//   NUVIO_RAIL=moderna    modern bar on (turns off the collapsing)
//   NUVIO_RAIL=recolhida  the profile's factory default: no rail
//
// Without the variable, nothing changes: the test remains the one from before.
// The mode goes in through the real path (an ajustes.txt read by ajustes_dir),
// in its OWN folder, and not in the test's NUVIO_DADOS — that one may have an
// ajustes.txt that the test wrote and that is not ours.
#ifndef NV_TESTS_RAIL_SHOT_H
#define NV_TESTS_RAIL_SHOT_H
#include "ajustes.h"
#include "menu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int rail_shot_ligado(void) {
  const char *m = getenv("NUVIO_RAIL");
  return m && *m;
}

// Reapplies the mode. Cheap (a two-line file) and idempotent: the test calls
// it before each capture, because some re-read their own ajustes.txt in the
// middle of the script and that would put the rail back to the default.
static void rail_shot_aplicar(void) {
  static char dir[512];
  const char *m = getenv("NUVIO_RAIL");
  char caminho[600];
  FILE *f;
  if (!m || !*m) return;
  if (!dir[0]) {
    const char *t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/nuvio-rail-shot-XXXXXX", t && *t ? t : "/tmp");
    if (!mkdtemp(dir)) { dir[0] = 0; return; }
  }
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  if (!f) return;
  // V_RAIL = { Recolhida, Fixa } and V_LIGA = { Ligado, Desligado }: the stored
  // index is the list's, so "modernSidebar 0" is ON.
  fprintf(f, "collapseSidebar %d\nmodernSidebar %d\n",
          strcmp(m, "recolhida") ? 1 : 0, strcmp(m, "moderna") ? 1 : 0);
  fclose(f);
  ajustes_dir(dir);
}

// Paints the rail on top of the already-drawn frame, with `destino` lit.
static void rail_shot_desenhar(int destino) {
  if (!rail_shot_ligado()) return;
  menu_definir_destino(destino);
  menu_desenhar(SDL_GetTicks());
}
#endif
