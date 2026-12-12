// PROOF OF ISSUE #42 ("Settings are not getting saved (in player caption
// settings mainly)"): the caption style (art/player.txt) was saved in the
// ART folder (SDL_GetBasePath()+"art"), not the DATA one — main.c only
// resolved that for settings.c (settings_dir). On a real TV, without a clean exit
// (the process is KILLED, not closed), what survives is what was written to the
// real data directory; the art folder is treated as a cache.
//
// This test runs in TWO separate PROCESSES on purpose — "kill the
// process and reopen" only proves something if it is a NEW process, with
// player.c's `static`s all back at their initial value. See tests/player_prefs.sh.
//
//   argv[1] == "write": opens a session, changes leg_cor/leg_borda, closes.
//   argv[1] == "read":      opens a NEW session and checks that the setting came
//                          from the file — and that the file is in the
//                          DATA folder (NUVIO_DADOS), not the art one.
#include "player.h"
#include "video.h"
#include "catalog.h"
#include "data.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  const char *data = getenv("NUVIO_DADOS");
  const char *art_img  = getenv("NUVIO_ARTE_TESTE");
  char pathData[600], pathArt[600];
  assert(data && *data && "defina NUVIO_DADOS (regra do repo: nunca ~/.nuvio)");
  assert(art_img && *art_img && "defina NUVIO_ARTE_TESTE");
  assert(argc >= 2);
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);

  // SAME SEQUENCE AS main.c: data_start resolves the real directory (honors
  // NUVIO_DADOS), player_dir receives data_dir() with dirArt as a fallback —
  // exactly the two lines added to main.c by this fix.
  data_start(art_img);
  player_dir(data_dir()[0] ? data_dir() : art_img);

  snprintf(pathData, sizeof pathData, "%s/player.txt", data);
  snprintf(pathArt,  sizeof pathArt,  "%s/player.txt", art_img);

  if (!strcmp(argv[1], "write")) {
    player_open(0, NULL);   // reads the file (it does not exist yet: stays at the default)
    VideoSubtitleStyle *e = player_sub_style();
    e->color = 3;          // azul (VIDEO_SUB_COLORS: white,yellow,green,blue,...)
    e->border = 2;         // sombra
    e->size2 = 150;
    e->delayMs = 1700;   // only for this playback, never goes to the file
    player_sub_style_changed();   // WRITES — and it is what was going to the wrong folder
    { FILE *fd = fopen(pathData, "r"); char line[160];
      assert(fd);
      while (fgets(line, sizeof line, fd)) assert(strncmp(line, "leg_atraso", 10));
      fclose(fd); }
    player_open(0, NULL); // outro titulo na mesma execucao
    assert(e->delayMs == 0 && e->color == 3 && e->size2 == 150);
    // Simulates a previous installation: the old key may remain on disk.
    { FILE *fd = fopen(pathData, "a"); assert(fd);
      fputs("leg_atraso 1700\n", fd); fclose(fd); }
    printf("[teste] gravado: cor=%d borda=%d tamanho=%d\n", e->color, e->border, e->size2);
    return 0;
  }

  if (!strcmp(argv[1], "read")) {
    // NEW PROCESS: subStyle goes back to the factory value (120,0,0,3,1,0,0,..)
    // until prefsRead() runs inside player_open.
    player_open(0, NULL);
    VideoSubtitleStyle *e = player_sub_style();
    FILE *fd;
    printf("[teste] lido: cor=%d borda=%d tamanho=%d\n", e->color, e->border, e->size2);
    if (e->color != 3 || e->border != 2 || e->size2 != 150 || e->delayMs != 0) {
      fprintf(stderr, "FALHOU: ajuste nao sobreviveu ao processo novo "
                       "(cor=%d borda=%d tamanho=%d, esperava 3/2/150)\n",
              e->color, e->border, e->size2);
      return 1;
    }
    fd = fopen(pathData, "r");
    if (!fd) {
      fprintf(stderr, "FALHOU: player.txt nao esta na pasta de DADOS (%s)\n", pathData);
      return 1;
    }
    fclose(fd);
    fd = fopen(pathArt, "r");
    if (fd) {
      fclose(fd);
      fprintf(stderr, "FALHOU: player.txt tambem foi escrito na pasta de ARTE (%s) — "
                       "a pasta errada continua recebendo o arquivo\n", pathArt);
      return 1;
    }
    printf("PASS: ajuste sobreviveu a um processo novo, gravado na pasta de dados.\n");
    return 0;
  }

  fprintf(stderr, "uso: %s escrever|ler\n", argv[0]);
  return 2;
}
