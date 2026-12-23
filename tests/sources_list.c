// Issue #132: "only 1 source listed, and the addons have more".
//
// The Sources sheet lists EVERYTHING the addons sent (the list from
// stream_set_list). What can remove a row from it is only what the person turns on in
// the sheet itself (provider, type, resolution) and the discarding of url-less torrents when there is
// no debrid at all (a row that would never play). Nothing automatic goes in
// here: neither "Fonte automatica" (Melhor fonte / Primeira da lista), nor
// "Qualidade maxima", nor the candidates the verification rejected, nor the
// TorBox not-cached mark.
//
// No network and no video SDL: only the in-memory list and the sheet's count.
#include "streams.h"
#include "settings.h"
#include "debrid.h"
#include "video.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define N_A 7   // "AIOStreams": direct, with a not-cached one in the middle
#define N_B 9   // "Torrentio": only infoHash (torrent without url)
#define N_C 4   // "MediaFusion": direct, a 4K above the cap
#define N_TOTAL (N_A + N_B + N_C)

static void direct(Stream *s, const char *prov, int k, int height_px, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->provider, sizeof s->provider, "%s", prov);
  snprintf(s->label2, sizeof s->label2, "%s %dp #%d", prov, height_px, k);
  snprintf(s->url, sizeof s->url, "https://%s.invalid/p/%d.%s", prov, k, mp4 ? "mp4" : "mkv");
  s->height_px = height_px;
  s->mp4 = mp4;
  s->fileIdx = -1;
}
static void torrent(Stream *s, const char *prov, int k, int height_px) {
  memset(s, 0, sizeof *s);
  snprintf(s->provider, sizeof s->provider, "%s", prov);
  snprintf(s->label2, sizeof s->label2, "%s %dp #%d", prov, height_px, k);
  snprintf(s->infoHash, sizeof s->infoHash, "%040d", k + 1);
  s->height_px = height_px;
  s->fileIdx = k;
}

static int build(Stream *l) {
  int q = 0, k;
  for (k = 0; k < N_A; k++) {
    direct(&l[q], "AIOStreams", k, k % 2 ? 1080 : 2160, k == 3);
    snprintf(l[q].addonName, sizeof l[q].addonName, "%s", "AIOStreams | Idioma Original");
    l[q].outsideCache = (k == 1 || k == 4);   // the AIOStreams "⏳"
    q++;
  }
  for (k = 0; k < N_B; k++) torrent(&l[q++], "Torrentio", k, 1080);
  for (k = 0; k < N_C; k++) direct(&l[q++], "MediaFusion", k, k ? 720 : 2160, 0);
  return q;
}

// Test settings in their own directory: "Fonte automatica" and "Qualidade
// maxima" are read from ajustes.txt as on the TV.
static void settings(const char *dir, int first, int quality) {
  char path_str[512];
  FILE *f;
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
  f = fopen(path_str, "w");
  assert(f);
  fprintf(f, "fonteAutoLocal %d\nqualidade %d\n", first, quality);
  fclose(f);
  settings_dir(dir);
  assert(settings_source_first() == first);
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  stream_sheet_event(&e);
  stream_sheet_update(1.0f / 60, 0);   // a frame passes between two keys
}

// The whole sheet, with what the automatic mode really does with the list: the
// remembered preferred one, the source playing, and the candidates that failed.
static void checkSheetFull(const Stream *l, int n, const char *scenario) {
  int i;
  stream_set_list(l, n);
  assert(stream_n() == N_TOTAL);
  // What the serial verification (fonteauto) does with one that did not work, and
  // what tryNextSourceVOD does with one that stalled: it leaves the QUEUE, not the list.
  for (i = 0; i < N_TOTAL; i += 2) stream_auto_delete(i);
  stream_prefer(5);
  stream_set_current(N_A + 2);
  stream_sheet_open();
  if (stream_sheet_n() != N_TOTAL) {
    printf("fontes_lista: %s: a folha mostra %d de %d fontes\n", scenario,
           stream_sheet_n(), N_TOTAL);
    exit(1);
  }
  // Every row is still pickable from the sheet, including the ones rejected by
  // the automatic mode and the not-cached ones: going down to the end and pressing OK picks the last.
  for (i = 0; i < N_TOTAL + 3; i++) keycode(SDLK_DOWN);
  keycode(SDLK_RETURN);
  { int esc = -1;
    assert(stream_sheet_chose(&esc));
    assert(esc == N_TOTAL - 1); }
  printf("sources_list: %s: %d of %d on the sheet\n", scenario, stream_sheet_n(), N_TOTAL);
}

int main(void) {
  Stream l[N_TOTAL];
  char dir[] = "/tmp/nuvio-fontes-lista-XXXXXX";
  int n;
  assert(mkdtemp(dir));
  n = build(l);
  assert(n == N_TOTAL);

  // With debrid: url-less torrents stay (debrid_resolve resolves them).
  debrid_set_key("torbox", "chave-de-teste");
  assert(debrid_active());

  settings(dir, 0, 0);   // Melhor fonte, no cap
  checkSheetFull(l, n, "best source");
  settings(dir, 1, 0);   // First in list
  checkSheetFull(l, n, "primeira da lista");
  settings(dir, 1, 2);   // Primeira da lista + 1080p cap: cap and preference
  checkSheetFull(l, n, "first in list, 1080p cap");
  settings(dir, 0, 3);   // Best source + 720p cap
  checkSheetFull(l, n, "best source, 720p cap");

  // The addons stay in the strip above the list; the other filters stay in the panel.
  stream_set_list(l, n);
  stream_sheet_open();
  assert(stream_sheet_n() == N_TOTAL);
  keycode(SDLK_UP);
  keycode(SDLK_RIGHT);
  assert(stream_sheet_n() == N_A);
  keycode(SDLK_RIGHT);
  assert(stream_sheet_n() == N_B);
  keycode(SDLK_RIGHT);
  assert(stream_sheet_n() == N_C);
  keycode(SDLK_ESCAPE);
  stream_sheet_open();   // reabrir volta a "Todos"
  assert(stream_sheet_n() == N_TOTAL);
  keycode(SDLK_ESCAPE);
  puts("sources_list: provider filter and the person's choice, and reopening goes back to all");

  // Type and resolution are independent: a 1080p torrent stays visible after
  // turning on both, and reopening clears the filters.
  stream_sheet_open();
  keycode(SDLK_UP);        // addons
  keycode(SDLK_UP);        // Filtros e Recarregar
  keycode(SDLK_RETURN);     // abre Filtros
  keycode(SDLK_RIGHT);      // Torrent
  keycode(SDLK_RETURN);
  assert(stream_sheet_n() == N_B);
  keycode(SDLK_DOWN);       // resolution
  keycode(SDLK_RIGHT);
  keycode(SDLK_RIGHT);      // 1080p
  keycode(SDLK_RETURN);
  assert(stream_sheet_n() == N_B);
  keycode(SDLK_ESCAPE);
  assert(stream_sheet_n() == N_B);
  keycode(SDLK_ESCAPE);
  stream_sheet_open();
  assert(stream_sheet_n() == N_TOTAL);
  keycode(SDLK_ESCAPE);
  puts("sources_list: type and resolution filters work and don't persist");

  // Reload has its own button at the top of the sources screen.
  stream_sheet_open();
  keycode(SDLK_UP); keycode(SDLK_UP); keycode(SDLK_RIGHT); keycode(SDLK_RETURN);
  assert(stream_sheet_is_open());
  assert(stream_sheet_reload());
  assert(!stream_sheet_reload());
  keycode(SDLK_ESCAPE);
  puts("fontes_lista: Recarregar acessível no topo");

  // With more addons than visible space, the control reaches the last tab.
  {
    Stream many[7];
    for (int i=0;i<7;i++) {
      char prov[32];
      snprintf(prov,sizeof prov,"Addon %d",i);
      direct(&many[i],prov,i,1080,0);
    }
    stream_set_list(many,7);
    stream_sheet_open();
    keycode(SDLK_UP);
    for (int i=0;i<7;i++) keycode(SDLK_RIGHT);
    assert(stream_sheet_n()==1);
    keycode(SDLK_DOWN);
    keycode(SDLK_RETURN);
    { int esc=-1; assert(stream_sheet_chose(&esc)); assert(esc==6); }
    puts("sources_list: last tab reachable with a full addon strip");
  }

  // WITH NO DEBRID AT ALL url-less torrents are dropped (they would never play), and the log says
  // how many. The direct ones from the other two addons all stay.
  debrid_forget();
  assert(!debrid_active());
  stream_set_list(l, n);
  stream_sheet_open();
  assert(stream_n() == N_A + N_C);
  assert(stream_sheet_n() == N_A + N_C);
  keycode(SDLK_ESCAPE);
  puts("sources_list: without debrid only torrents without a url go out");
  return 0;
}
