// Where the person was on the home: survives REASSEMBLY and dies on CLOSING.
//
// Two things this file charges for, which no other test sees:
//   (a) `columnRemembered[]` and `scrollX[]` cross a reassembly — it was what
//       died in focus_start's memset, and the defect focus.h says the
//       structure exists to avoid. It is the "go to the detail and come back", and also the
//       ~16 republications the discovery does at startup;
//   (b) #95: REOPENING THE APP returns no column at all. Every row starts on the
//       first poster and nothing is written to disk about it — neither by
//       home_end nor by a stopped focus.
//
// No window, network or TV, like tests/home_layout.c: includes src/home.c directly.
#include <assert.h>
#include "../src/home.c"

void art_cache_mark_group(int group2, const char *url, int variant_one, int essential_one, int emUse) {
  (void)group2; (void)url; (void)variant_one; (void)essential_one; (void)emUse;
}
void art_cache_clear_refs_group(int group2) { (void)group2; }
void art_cache_stats_request(void) {}
void tex_cache_mark_larg(int group2, const char *url, float larg, int essential_one, int emUse) {
  (void)group2; (void)url; (void)larg; (void)essential_one; (void)emUse;
}
int tex_failed(const char *url) { (void)url; return 0; }
int tex_width_source(const char *url) { (void)url; return 0; }
Uint32 SDL_GetTicks(void) { return 0; }

// IN-MEMORY DISK STUB, and not the empty stubs of home_layout.c: here the
// write/read cycle IS the subject of the test, so data_write has to return
// afterwards what it received before. A real file in /tmp would give the same
// proof and also leave garbage between runs.
#define TEST_MAX_FILE 8
static char *fileName[TEST_MAX_FILE], *fileGiven[TEST_MAX_FILE];
static int   nFile;

char *data_read(const char *name_str) {
  for (int i = 0; i < nFile; i++)
    if (!strcmp(fileName[i], name_str)) return strdup(fileGiven[i]);
  return NULL;
}
// How many times home-pos.txt (or any successor of it) was written. #95
// demands ZERO: see block (b).
static int wrotePos;
int data_write(const char *name_str, const char *content) {
  if (strstr(name_str, "home-pos")) wrotePos++;
  for (int i = 0; i < nFile; i++)
    if (!strcmp(fileName[i], name_str)) {
      free(fileGiven[i]); fileGiven[i] = strdup(content); return 1;
    }
  if (nFile >= TEST_MAX_FILE) return 0;
  fileName[nFile] = strdup(name_str); fileGiven[nFile] = strdup(content); nFile++;
  return 1;
}
// The home position is written through HERE, and not through data_write: the only difference
// between the two is when Tizen flushes to IndexedDB (see
// data_write_light), which does not exist in this test. The stub delegates so there are not
// two copies of the fake disk — with two, writing through one path and reading through the
// other would start returning NULL and the test would blame the home, not the stub.
int data_write_light(const char *name_str, const char *content) {
  return data_write(name_str, content);
}
// NULL on purpose, as in home_layout.c: rows.c exits early in load() and
// the local choice is born empty, which is the state of someone who never opened the app.
char *data_path(char *dst, unsigned size, const char *name_str) {
  (void)dst; (void)size; (void)name_str; return NULL;
}
int   data_erase(const char *name_str) { (void)name_str; return 1; }
void  data_mark_dirty(int light) { (void)light; }
void  sync_protect_settings_local(void) {}
int   profiles_active(void) { return 1; }
const char *addons_base_by_id(const char *id) { (void)id; return ""; }
const char *addons_name_by_id(const char *id) { (void)id; return ""; }

// Index of the row with key `chave`, or -1.
static int idx(const char *key2) {
  for (int r = 0; r < nRows; r++)
    if (!strcmp(rows[r].key2, key2)) return r;
  return -1;
}

// "Freshly opened app" state: focus zeroed and scroll at zero, with the live
// tables empty. It is exactly what home_start leaves before the
// first assembly — and, since #95, it is ALL it leaves: there is no disk
// read to imitate here.
static void reopen(void) {
  memset(&focus, 0, sizeof focus);
  memset(scrollX, 0, sizeof scrollX);
  memset(velX, 0, sizeof velX);
  nPosLive = 0; posLiveFocus[0] = 0; posLiveCol = 0;
}

static void build(CatItem *items, CatRow *rows_, int n) {
  cat_set_all(items, 48, rows_, n);
  rowsApplied = -1;          // forces the reassembly even without a catalog change
  syncRows();
}

int main(void) {
  // The cap at the maximum: the factory limit (7) would cut rows and change the
  // set between one assembly and another, which is precisely what case (b)
  // wants to isolate.
  row_set_limit(ROW_LIMIT_MAX);

  CatItem *items = calloc(48, sizeof *items);
  CatRow yesterday[6] = {0}, today[6] = {0};
  assert(items);
  for (int i = 0; i < 6; i++) {
    snprintf(yesterday[i].key2,  sizeof yesterday[i].key2,  "pos_%d", i);
    snprintf(yesterday[i].title_text, sizeof yesterday[i].title_text, "Lista %d", i);
    snprintf(yesterday[i].base,   sizeof yesterday[i].base,   "https://example.invalid/addon");
    snprintf(yesterday[i].kind,   sizeof yesterday[i].kind,   "movie");
    snprintf(yesterday[i].catId,  sizeof yesterday[i].catId,  "pos%d", i);
    yesterday[i].ini = i * 4; yesterday[i].n = 4;
    today[i] = yesterday[i];
    snprintf(today[i].key2, sizeof today[i].key2, "outra_%d", i);
    snprintf(today[i].catId, sizeof today[i].catId, "outra%d", i);
  }
  for (int i = 0; i < 48; i++) snprintf(items[i].imdb, sizeof items[i].imdb, "tt-item-%d", i);

  build(items, yesterday, 6);
  int target = idx("pos_3"), neighbor = idx("pos_1");
  assert(target > 0 && neighbor >= 0 && target != neighbor);

  keyPressed = 1;   // the person has already moved; the case before that is at the end

  // The person stopped at column 2 of "pos_3", and had already been at column 3 of
  // "pos_1" — and it is this second one that only `columnRemembered[]` knows.
  focus.row = target; focus.column = 2;
  focus.columnRemembered[target] = 2;
  focus.columnRemembered[neighbor] = 3;
  scrollX[target] = 240.0f;

  // --- (a) columnRemembered crosses the reassembly ----------------------------
  //
  // Swapping two rows changes the catalog revision, so the
  // assembly really runs and the INDICES move — which is the point: storing by
  // index would hand one row's column to another row.
  { CatRow t = yesterday[1]; yesterday[1] = yesterday[4]; yesterday[4] = t; }
  cat_set_all(items, 48, yesterday, 6);
  syncRows();
  target = idx("pos_3"); neighbor = idx("pos_1");
  assert(target >= 0 && neighbor >= 0);
  assert(focus.row == target && focus.column == 2);
  assert(scrollX[target] == 240.0f);
  assert(focus.columnRemembered[neighbor] == 3);
  // And the column memory does what focus.h promises again: going down and up
  // returns column 3, not column 0.
  focus.row = neighbor; focus.column = focus.columnRemembered[neighbor];
  assert(focus.column == 3);

  // The incremental response for the same key inserts another item before the focus.
  // The column changes, but the ID that was focused is still the same.
  { CatItem *change = calloc(48, sizeof *change);
    assert(change);
    memcpy(change, items, sizeof *change * 48);
    { CatItem t = change[12]; change[12] = change[14]; change[14] = t; }
    focus.row = idx("pos_3"); focus.column = 2;
    cat_set_all(change, 48, yesterday, 6);
    syncRows();
    assert(focus.column == 0);
    free(change);
  }

  // --- (b) #95: reopening starts at the first poster --------------------------
  //
  // The person closes the app at column 2 of "pos_3", with the row scrolled 240 px.
  // Reopening has to return the WHOLE home at column 0 — it was the literal
  // request in the issue ("I would expect the row to start from the first tile again").
  focus.row = target; focus.column = 2;
  focus.columnRemembered[target] = 2;
  scrollX[target] = 240.0f;
  home_end();
  // NO home-pos.txt WAS WRITTEN. This is the side of #95 that an assertion about
  // columns does not cover: as long as the file exists, it is enough for someone to start
  // reading it again at startup for the defect to reappear in full.
  assert(wrotePos == 0);

  reopen();
  build(items, yesterday, 6);
  target = idx("pos_3"); neighbor = idx("pos_1");
  assert(target >= 0 && neighbor >= 0);
  assert(focusHero);
  assert(focus.row == 0 && focus.column == 0);
  for (int r = 0; r < nRows; r++) {
    assert(focus.columnRemembered[r] == 0);
    assert(scrollX[r] == 0.0f);
  }
  // And it still writes nothing after the home assembles.
  home_end();
  assert(wrotePos == 0);

  // --- (c) #95 again ("It's back", 1.4.3): the CACHE against the NETWORK ---------
  //
  // Startup assembles the home first with the cache's catalog (yesterday's
  // list) and, tens of seconds later on Tizen, with the network's. Since the
  // incremental home (9b17d38, 1.4.2) the reassembly finds each row again by the ID
  // of the item that was in the remembered column — and in a row nobody touched
  // that column is 0, whose item is YESTERDAY'S FIRST. In a list that changes
  // order every day (Top 100, trending) it is today in column 3 or 4, and the
  // remembered column went along: going down to the row landed on the 3rd/4th movie
  // without the person having touched anything in this session.
  reopen();
  build(items, yesterday, 6);                   // cache: pos_3 = 12,13,14,15
  target = idx("pos_3");
  assert(target >= 0 && focus.columnRemembered[target] == 0);
  { CatItem *net = calloc(48, sizeof *net);
    assert(net);
    memcpy(net, items, sizeof *net * 48);
    posCapture();                           // the frame before the network arrives
    // The network brings the same row reordered: yesterday's first (12) fell
    // to column 3.
    { CatItem t = net[12]; net[12] = net[13]; net[13] = net[14];
      net[14] = net[15]; net[15] = t; }
    cat_set_all(net, 48, yesterday, 6);
    syncRows();
    for (int r = 0; r < nRows; r++) {
      if (focus.columnRemembered[r] != 0)
        fprintf(stderr, "FAILED: row %s opened at column %d after the network\n",
                rows[r].key2, focus.columnRemembered[r]);
      assert(focus.columnRemembered[r] == 0);
      assert(scrollX[r] == 0.0f);
    }
    assert(focusHero && focus.column == 0);
    // Going down from the highlight to the row starts at the first poster.
    focus.row = idx("pos_3"); focus.column = focus.columnRemembered[focus.row];
    assert(focus.column == 0);
    // And what the session chose keeps following the item: the person went to
    // column 2 (item 14 in the network's order) and the list changed again.
    focus.column = 2;
    // The snapshot home_update takes every frame, before the discovery
    // thread swaps the catalog block.
    posCapture();
    { CatItem t = net[12]; net[12] = net[14]; net[14] = t; }
    cat_set_all(net, 48, yesterday, 6);
    syncRows();
    assert(focus.row == idx("pos_3") && focus.column == 0);
    // Walking ALONG the row takes the memory with it: the row was entered on
    // column 0 and the person went on to column 3. The next publish must follow
    // the card under the focus, not the one the row was entered on.
    posCapture();
    focus.column = 3;
    posCapture();
    { CatItem t = net[13]; net[13] = net[15]; net[15] = t; }
    cat_set_all(net, 48, yesterday, 6);
    syncRows();
    assert(focus.row == idx("pos_3") && focus.column == 1);
    free(net);
  }

  // THE SCHEDULE ROW opens on what is to come, and what was watched arrives on its left later:
  // a row nobody walked goes to its new start, one that was walked stays on its card, which is
  // not always the first card of that show.
  { Row keep = rows[0];
    Row *f = &rows[0];
    HomePos p;
    int past[] = { 1, 2 }, next[] = { 3, 1, 4, 5 }, step;
    memset(f, 0, sizeof *f);
    snprintf(f->key2, sizeof f->key2, "%s", ROW_SCHEDULE_KEY);
    f->schedule = f->usesItems = 1;
    f->n = 4;
    for (int i = 0; i < 4; i++) { f->items[i] = next[i]; f->agE[i] = (short)(20 + i); snprintf(f->agDay[i], 12, "2027-01-0%d", i + 1); }
    assert(rowStart(0) == 0);
    memset(&p, 0, sizeof p);
    snprintf(p.key2, sizeof p.key2, "%s", ROW_SCHEDULE_KEY);
    // The two watched cards come in; title 1 is now there twice.
    f->n = 6; f->agPast = 2;
    for (int i = 5; i >= 2; i--) { f->items[i] = f->items[i - 2]; f->agE[i] = f->agE[i - 2]; memcpy(f->agDay[i], f->agDay[i - 2], 12); }
    for (int i = 0; i < 2; i++) { f->items[i] = past[i]; f->agE[i] = (short)(i + 1); snprintf(f->agDay[i], 12, "2026-12-2%d", i + 1); }
    assert(rowStart(0) == 2);
    step = (int)stepRow(0);
    posApplySchedule(0, &p);
    assert(focus.columnRemembered[0] == 2);
    p.column = 1; p.ep = 21; p.scrollX = 0;
    snprintf(p.day, sizeof p.day, "2027-01-02");
    snprintf(p.itemId, sizeof p.itemId, "%s", cat_item(1)->imdb);
    posApplySchedule(0, &p);
    assert(focus.columnRemembered[0] == 3);              // not 0, the episode that was watched
    assert(abs((int)scrollX[0] - 2 * step) <= 4);        // and it did not move on the screen
    f->n = 2;                                            // nothing to come: the last one watched
    assert(rowStart(0) == 1);
    rows[0] = keep; scrollX[0] = 0.0f; }

  // Before the first key, one row at a time opens on the first card, whatever row
  // comes in while the catalog is still arriving.
  keyPressed = 0;
  focus.row = 2; focus.column = 1;
  rowsApplied = -1; syncRows();
  assert(focus.row == 0 && focus.column == 0);

  free(items);
  for (int i = 0; i < nFile; i++) { free(fileName[i]); free(fileGiven[i]); }
  puts("home pos: PASS (rebuild keeps column, reopening resets and doesn't write, cache x network doesn't move column — #95)");
  return 0;
}
