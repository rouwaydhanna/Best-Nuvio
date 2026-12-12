// THE HOME ROW ORDER, from registration to the first move.
//
// Report: "when I touch the home reordering it screws up, it throws the top one
// down and isn't saving properly". The cause wasn't the move: it was what
// happens AT THE FIRST move. `linhas[]` was born in REGISTRATION order — which
// is the order in which each row appeared — and the fixed ones ("Continuar
// assistindo", "Amigos assistindo") are registered by home.c after the catalog
// ones. While nobody reorders, row_merge returns the identity and it doesn't
// show; at the first row_move the local order becomes authority and the whole
// home jumps to the registration order, dropping the fixed ones to the end.
#include "rows.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Doubles: the test doesn't bring up data.c nor touch disk. The path returns
// NULL on purpose — that way load() exits early and the list starts empty,
// which is the state of someone who never opened the app.
static int usesFile;
int data_write(const char *name_str, const char *content) {
  // WITH A FILE ON, IT REALLY WRITES. Without this the gravar/carregar pair can't
  // be tested: the write became a no-op and the re-read always returned the
  // previous file — a test that would pass with the write broken.
  if (usesFile) {
    char path_str[600];
    FILE *f;
    snprintf(path_str, sizeof path_str, "/tmp/%s", name_str);
    f = fopen(path_str, "w");
    if (!f) return 0;
    fputs(content, f);
    fclose(f);
    return 1;
  }
  (void)name_str; (void)content; return 1;
}
// NULL until the full-table test writes the real file: a line read from disk is
// born with vista=0, which is what separates "dead" from "hasn't assembled yet"
// in rows.c's rescue. Registering through the API would mark vista=1 and the
// test would measure something else.
char *data_path(char *dst, unsigned size, const char *name_str) {
  if (!usesFile) { (void)dst; (void)size; (void)name_str; return NULL; }
  snprintf(dst, size, "/tmp/%s", name_str);
  return dst;
}
void row_test_reload(void);
void row_test_forget_view(int i);

// The order the HOME draws: fixed first, catalog after.
static const char *DA_HOME[] = { "continuar", "amigos", "catA", "catB", "catC" };
#define N_HOME 5

static void check(const char *when, const char *const *expected, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (strcmp(row_key(i), expected[i])) {
      printf("FAILED (%s): position %d is \"%s\", expected \"%s\"\n",
             when, i, row_key(i), expected[i]);
      assert(0);
    }
}

// The home asks row_merge in what order to draw; it returns the already-sorted
// keys, which is what the person sees on screen.
static void orderDaHome(const char **out2) {
  int ord[16], q, k;
  q = row_merge(DA_HOME, N_HOME, ord, 16);
  assert(q == N_HOME);
  for (k = 0; k < q; k++) out2[k] = DA_HOME[ord[k]];
}

int main(void) {
  const char *view[N_HOME];
  int i;

  // REGISTRATION IN THE WRONG ORDER on purpose: it's the app's real order, in
  // which catalog rows come in through discovery and the fixed ones through
  // home.c afterwards.
  row_register("catA", "Popular - Movies", "Cinemeta", "movie", -1);
  row_register("catB", "Trending", "TMDB", "movie", -1);
  row_register("catC", "For You", "Xperience", "series", -1);
  row_register("continuar", "Continue Watching", "", "", 9);
  row_register("amigos", "Friends watching", "", "", 6);
  assert(row_n() == N_HOME);

  // Without a local order, the home doesn't change: row_merge returns the identity.
  orderDaHome(view);
  for (i = 0; i < N_HOME; i++) assert(!strcmp(view[i], DA_HOME[i]));
  puts("ok  without a local order home stays as discovery delivered it");

  // 1. THE SETTINGS LIST NOW MIRRORS THE HOME. Before this it showed
  //    catA, catB, catC, continuar, amigos — a list nobody sees on the home.
  row_mirror_order(DA_HOME, NULL, N_HOME);
  check("after mirroring", DA_HOME, N_HOME);
  puts("ok  Settings shows the same order as home");

  // 2. THE FIRST MOVE MOVES ONE ROW, and doesn't reshuffle everything. Raises
  //    "catA" (index 2) one position: it swaps with "amigos" and nothing else
  //    changes. This is where "continuar" and "amigos" used to collapse to the
  //    end.
  assert(row_move(2, -1) == 1);
  { const char *expected[] = { "continuar", "catA", "amigos", "catB", "catC" };
    check("after moving", expected, N_HOME);
    orderDaHome(view);
    for (i = 0; i < N_HOME; i++)
      if (strcmp(view[i], expected[i])) {
        printf("FAILED (home): position %d is \"%s\", expected \"%s\"\n",
               i, view[i], expected[i]);
        assert(0);
      }
    assert(!strcmp(view[0], "continuar")); }
  puts("ok  the first move moves a single row");

  // 3. AFTER REORDERING, the person rules: mirroring becomes a no-op, otherwise
  //    the next home reassembly would undo their choice.
  row_mirror_order(DA_HOME, NULL, N_HOME);
  { const char *expected[] = { "continuar", "catA", "amigos", "catB", "catC" };
    check("mirroring after moving", expected, N_HOME); }
  puts("ok  mirroring doesn't undo the person's choice");

  // 4. A NEW ROW is neither lost nor steals the top: it goes at the end.
  row_register("catD", "Netflix", "AIOStreams", "series", 12);
  { const char *withD[] = { "continuar", "amigos", "catA", "catB", "catC", "catD" };
    int ord[16], q, k;
    q = row_merge(withD, 6, ord, 16);
    assert(q == 6);
    assert(!strcmp(withD[ord[0]], "continuar"));
    for (k = 0; k < q; k++) if (!strcmp(withD[ord[k]], "catD")) assert(k == 5); }
  puts("ok  fileira nova entra no fim");

  // 5. WHERE THE ROW CAME FROM. The report: "show what is a list and what is a
  //    catalog". The answer comes from the KEY, so it's tested without SDL,
  //    without network and without disk — and without depending on who
  //    registered first.
  assert(row_origin_of("continue_watching") == ROW_ORIGIN_APP);
  assert(row_origin_of("social_activity")   == ROW_ORIGIN_APP);
  assert(row_origin_of("last_session")      == ROW_ORIGIN_APP);
  assert(row_origin_of("collection_a24")    == ROW_ORIGIN_COLLECTION);
  // A key that only STARTS similar isn't a collection: the prefix has to be exact.
  assert(row_origin_of("collections_movie_x") == ROW_ORIGIN_CATALOG);
  assert(row_origin_of("com.linvo.cinemeta_movie_top") == ROW_ORIGIN_CATALOG);
  // An empty key falls to the conservative handling, the same shapePinned already
  // gave: without a key, the card's shape isn't this screen's choice.
  assert(row_origin_of("") == ROW_ORIGIN_APP);
  assert(row_origin_of(NULL) == ROW_ORIGIN_APP);
  puts("ok  the origin comes from the key, not from a new field in the file");

  // 6. THE ORIGIN RULES THE CARD'S SHAPE. They're the same question and can't have
  //    two key lists: whoever adds a new synthetic key would have to remember
  //    both.
  for (i = 0; i < row_n(); i++)
    assert(row_accepts_kind(i) == (row_line_origin(i) == ROW_ORIGIN_CATALOG));
  puts("ok  so catalogo de addon escolhe a forma do card");

  // 7. WHAT GOES ALONG WITH THE ORIGIN. Addon and type: the FIRST one that knows
  //    fills in, because there are two registrars (discovery and home) and only
  //    one knows the addon. Count: the LAST one rules, because it's a snapshot
  //    of now.
  { int cat = -1;
    for (i = 0; i < row_n(); i++) if (!strcmp(row_key(i), "catA")) cat = i;
    assert(cat >= 0);
    assert(!strcmp(row_line_addon(cat), "Cinemeta"));
    assert(!strcmp(row_line_content(cat), "Movies"));
    // Hasn't been assembled in this session yet: -1 is "don't know", not "empty".
    assert(row_line_items(cat) == -1);
    // The home registers the SAME key without knowing the addon and with the count.
    row_register("catA", "Popular", "", "movie", 11);
    assert(!strcmp(row_line_addon(cat), "Cinemeta"));   // wasn't deleted
    assert(row_line_items(cat) == 11);
    row_register("catA", "Popular", "OutroAddon", "movie", 12);
    assert(!strcmp(row_line_addon(cat), "Cinemeta"));   // o primeiro manda
    assert(row_line_items(cat) == 12);                  // o ultimo manda
    // An app row has no addon or type, and that is information, not absence.
    for (i = 0; i < row_n(); i++) if (!strcmp(row_key(i), "continuar")) cat = i;
    assert(!row_line_addon(cat)[0] && !row_line_content(cat)[0]);
    assert(row_line_items(cat) == 9); }
  puts("ok  addon e tipo: quem souber primeiro; contagem: quem souber por ultimo");

  // 8. REGISTERING AGAIN DOESN'T REWRITE THE FILE. Discovery registers the same
  //    keys every sync cycle and the count changes on almost all of them. If that
  //    bumped `revisao`, the home would reassemble forever — and the file would
  //    be rewritten in flash for nothing. It was the defect the flickering name
  //    already caused; the count is MUCH more likely to change than the name.
  { unsigned before;
    // Flushes what was left pending from the steps above (the new key from step
    // 4), to measure ONLY the effect of registering again what already exists.
    row_write_log();
    before = row_revision();
    for (i = 0; i < 5; i++) {
      row_register("catA", "Popular", "Cinemeta", "movie", 10 + i);
      row_write_log();
    }
    assert(row_revision() == before); }
  puts("ok  a new count doesn't rewrite the file or bump the revision");


  // LAST, and on purpose: this case calls row_forget() and restarts the list
  // from zero. In the middle of the file it knocked down the following tests,
  // which remain chained on the state left by the previous one.
  // A HALF-BUILT HOME DOESN'T DEMOTE WHAT IT DIDN'T SEE. Issue #30. A HALF-BUILT HOME DOESN'T DEMOTE WHAT IT DIDN'T SEE. Issue #30.
  //
  // At startup the home publishes in ~16 stages: the catalogs come in first and
  // the account's collections arrive AFTER all of them. Each of those stages
  // called this function. The old version rebuilt the whole list — the screen's
  // keys first, "everything else" behind — so each early stage pushed the
  // collection to the end, the row limit cut it, and once cut it never came back
  // to the screen to be promoted. The reporter could only bring it back by
  // turning it off and on by hand, and the next startup demoted it again.
  //
  // The assertion is about the POSITION of whoever is absent: "colecao" has to
  // stay at index 2 after a reassembly that only knows catB and catA.
  { const char *order[] = { "continuar", "amigos", "colecao", "catB", "catA" };
    const char *halfHome[] = { "catB", "catA" };
    int j;
    row_forget();
    for (j = 0; j < 5; j++) row_register(order[j], order[j], "", "movie", 3);
    check("before half home", order, 5);
    row_mirror_order(halfHome, NULL, 2);
    // catB and catA occupied indices 3 and 4 and are the only ones the screen saw;
    // they may swap with each other, and nobody else may move from their place.
    { const char *expected[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      check("half home doesn't demote the missing one", expected, 5); }
    // And when the screen sees the two in INVERTED order, the swap happens — within
    // the same two slots. Without this half the test would pass with a function
    // that simply does nothing.
    { const char *inverted[] = { "catA", "catB" };
      const char *expected[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      row_mirror_order(inverted, NULL, 2);
      check("the screen swaps what it knows", expected, 5); }
    // A KEY THE LIST DOESN'T KNOW, in the first position. This is the most common
    // REAL case and the only one that separates the right implementation from a
    // plausible wrong one: "last_session" enters the list the home passes
    // (home.c) but is NOT registered, so find() returns -1 for it.
    //
    // A revision swapped `slots[k++]` for `slots[i]` and the whole suite passed,
    // including the two cases above — because in them all the keys were known and
    // i coincided with k. With the unknown one in front the two stop coinciding,
    // and the wrong variant permutes nothing.
    { const char *withOrphan[] = { "last_session", "catB", "catA" };
      const char *expected[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      row_mirror_order(withOrphan, NULL, 3);
      check("unknown key in front doesn't misalign", expected, 5); }
    // NULL, repeated, and n greater than the list: none of them may write out of bounds.
    { const char *dirty[4]; const char *expected[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      dirty[0] = NULL; dirty[1] = "catA"; dirty[2] = "catA"; dirty[3] = "catB";
      row_mirror_order(dirty, NULL, 4);
      check("NULL and repeated key don't break", expected, 5); } }
  puts("ok  half-built home doesn't push the collection to the end (#30)");

  // MOVING THE WHOLE ADDON BLOCK. The Settings sheet has two modes: row by row
  // (row_move) and block (row_move_group), which swaps ALL the addon's lines
  // with the neighboring block at once. Without it, bringing all of Xperience up
  // was N moves — one per addon catalog.
  row_forget();
  row_register("continue_watching", "Continue", "", "", 5);
  row_register("cineA", "Top", "Cinemeta", "movie", 10);
  row_register("cineB", "Popular", "Cinemeta", "series", 10);
  row_register("xpA", "For You", "Xperience", "movie", 12);
  row_register("xpB", "Trending", "Xperience", "series", 12);
  { const char *o0[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    check("blocks before moving", o0, 5); }
  // Raises the whole Xperience BLOCK (starting from line xpB, on purpose —
  // the function has to find the block's extent by itself).
  { int new_one = row_move_group(4, -1);
    const char *o1[] = { "continue_watching", "xpA", "xpB", "cineA", "cineB" };
    check("bloco Xperience subiu inteiro", o1, 5);
    assert(new_one == 2);   // xpB: index 4 -> 2 (jumped the Cinemeta block of 2)
  }
  // And goes back down, swapping with the whole Cinemeta block at once.
  { int new_one = row_move_group(2, 1);
    const char *o2[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    check("bloco Xperience desceu inteiro", o2, 5);
    assert(new_one == 4); }
  // Edge: the top doesn't go up because there's nothing above.
  { int new_one = row_move_group(0, -1);
    assert(new_one == 0);
    const char *o3[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    check("top doesn't go up any more", o3, 5); }
  puts("ok  moving a block swaps the whole addon with its neighbor");

  // GROUP BY ADDON. When the order came mixed from the account, the action
  // gathers each addon's lines: app fixed ones first, collections after,
  // catalogs by addon in order of first appearance — and within the addon the
  // relative order is preserved (the sort is stable).
  row_forget();
  row_register("xpA", "For You", "Xperience", "movie", 12);
  row_register("continue_watching", "Continue", "", "", 5);
  row_register("cineA", "Top", "Cinemeta", "movie", 10);
  row_register("xpB", "Trending", "Xperience", "series", 12);
  row_register("collection_a24", "A24", "", "", 8);
  row_register("cineB", "Popular", "Cinemeta", "series", 10);
  row_sort_by_addon();
  { const char *o4[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    check("ordenar por addon", o4, 6); }
  // Idempotent: sorting again changes nothing.
  row_sort_by_addon();
  { const char *o5[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    check("ordenar por addon (2a vez)", o5, 6); }
  puts("ok  grouping by addon joins the catalogs without shuffling the addon");

  // A FULL TABLE DOESN'T SWALLOW A LIVE KEY. The owner's file filled ROW_MAX with
  // dead AICat keys (a new one every cycle) and FrostView's collection appeared
  // on the home without ever entering the sheet. The rescue takes the slot of a
  // dead line with no choice; a line with a choice (turned off, shape, size) is
  // not a victim.
  row_forget();
  { int j;
    // The dead ones come FROM THE FILE: that's how they really exist — loaded at
    // startup, never declared in this session (vista=0). Through the registrar
    // they would be seen and the rescue certainly wouldn't touch them.
    FILE *fpath = fopen("/tmp/fileirasui.txt", "w");
    assert(fpath);
    // fields: key \t hidden \t type \t size \t title — 0/0/1 are the
    // PADROES de quem nunca foi escolhida (tipo AUTO=0, tamanho PADRAO=1).
    for (j = 0; j < ROW_MAX; j++)
      fprintf(fpath, "linha morta_%d\t0\t0\t1\tMorta %d\n", j, j);
    fclose(fpath);
    usesFile = 1;
    row_test_reload();
    assert(row_n() == ROW_MAX);
    // Two with a choice: one turned off, one with a changed shape. Neither may be
    // a victim of the rescue.
    row_toggle(10);
    row_cycle_kind(20);
    // The home shows only three keys: two dead and ONE NEW.
    { const char *home[] = { "morta_5", "nova_frostview", "morta_7" };
      const char *ttl[]  = { "Morta 5", "FrostView", "Morta 7" };
      row_mirror_order(home, ttl, 3);
      assert(row_n() == ROW_MAX);   // the table stays full, doesn't overflow
      { int v = -1;
        for (j = 0; j < row_n(); j++)
          if (!strcmp(row_key(j), "nova_frostview")) v = j;
        assert(v >= 0);                          // a nova entrou
        assert(!strcmp(row_title(v), "FrostView")); // and with the title, not the key
        assert(row_line_in_home(v)); }
      // The two chosen ones stay on the list.
      { int has10 = 0, has20 = 0;
        for (j = 0; j < row_n(); j++) {
          if (!strcmp(row_key(j), "morta_10")) { has10 = 1; assert(row_line_hidden(j)); }
          if (!strcmp(row_key(j), "morta_20")) { has20 = 1; assert(row_line_kind(j) == 1); }
        }
        assert(has10 && has20); } } }
  puts("ok  full table: a live key takes the slot of an unchosen dead row");

  // A TABLE FULL ONLY OF LINES WITH A CHOSEN SHAPE (the owner's C9, 20/09/2026:
  // 283 from Xperience with type 2/3/4, the rest hidden). Before: "nothing
  // expendable", the new key stayed out — and, worse, "Continuar assistindo"
  // (AUTO/default, at startup neither inHome nor vista) had been evicted and
  // came back AT THE END. Now: (a) an app row never leaves; (b) the first
  // `limite` turned-on ones don't leave; (c) with no purely expendable one, the
  // last one outside the home leaves EVEN with a chosen shape.
  row_forget();
  { int j;
    FILE *fpath = fopen("/tmp/fileirasui.txt", "w");
    assert(fpath);
    fprintf(fpath, "limite 7\nordem 1\n");
    fprintf(fpath, "linha continue_watching\t0\t0\t1\tContinuar assistindo\n");
    fprintf(fpath, "linha social_activity\t0\t0\t1\tAmigos assistindo\n");
    fprintf(fpath, "linha xp_1\t0\t2\t1\tXperience 1\n");
    for (j = 2; j < ROW_MAX; j++)
      fprintf(fpath, "linha xp_%d\t0\t2\t1\tXperience %d\n", j, j);
    fclose(fpath);
    usesFile = 1;
    row_test_reload();
    assert(row_n() == ROW_MAX);
    row_register("canal_novo", "Channels", "addon", "tv", 12);
    assert(row_n() == ROW_MAX);
    { int v = -1, cw = -1, so = -1, ult = -1;
      for (j = 0; j < row_n(); j++) {
        if (!strcmp(row_key(j), "canal_novo")) v = j;
        if (!strcmp(row_key(j), "continue_watching")) cw = j;
        if (!strcmp(row_key(j), "social_activity")) so = j;
        { char u[16]; snprintf(u, sizeof u, "xp_%d", ROW_MAX - 1);
          if (!strcmp(row_key(j), u)) ult = j; }
      }
      assert(v == row_n() - 1);        // the new one came in, at the end
      assert(cw == 0 && so < 0);       // legacy social left; continue stayed
      assert(!strcmp(row_key(1), "xp_1"));
      assert(ult < 0);                 // the LAST one with a shape left, not one from the top
      for (j = 2; j < 7; j++) {        // as primeiras `limite` ligadas ficaram
        char k[16]; snprintf(k, sizeof k, "xp_%d", j);
        assert(!strcmp(row_key(j), k));
      } } }
  puts("ok  table full of chosen ones only: app row and top of home never leave");

  // MOVING SKIPS A LINE OUTSIDE THE HOME. The ghost in the middle doesn't eat the
  // move: the row swaps with the next LIVE one, and the home changes along.
  row_forget();
  row_register("vivoA", "A", "Cinemeta", "movie", 4);
  row_register("fantasma", "G", "AICat", "movie", 4);
  row_register("vivoB", "B", "Cinemeta", "movie", 4);
  row_remove(1);                   // the ghost is HIDDEN: it's the one that's transparent
  { const char *home[] = { "vivoA", "vivoB" };
    row_mirror_order(home, NULL, 2);
    assert(row_move(0, 1) == 2);   // A goes past the hidden one and stops after B
    { const char *order[] = { "vivoB", "fantasma", "vivoA" };
      check("vivo pulou a fantasma", order, 3); }
    // And the home reflects it: A after B.
    { int ord[8], q = row_merge(home, 2, ord, 8);
      assert(q == 2);
      assert(!strcmp(home[ord[0]], "vivoB") && !strcmp(home[ord[1]], "vivoA")); } }
  puts("ok  moving skips a hidden row");

  // The Addons list also shows the turned-off lines. Their arrows must move
  // exactly one position, without jumping over them like the old sheet.
  row_forget();
  row_register("catA", "A", "X", "movie", 1);
  row_register("continue_watching", "Continue", "", "", 1);
  row_register("collection_1", "Colecao", "", "", 1);
  row_register("catB", "B", "X", "series", 1);
  row_remove(2);
  assert(row_swap_positions(3, 2) == 2);
  { const char *order[] = { "catA", "continue_watching", "catB", "collection_1" };
    check("Addons moves together with the disabled one", order, 4); }
  assert(row_state(3) == ROW_OUTSIDE);
  assert(row_swap_positions(0, 2) == 2);
  { const char *order[] = { "catB", "continue_watching", "catA", "collection_1" };
    check("Addons keeps the app row", order, 4); }
  assert(row_swap_positions(0, 1) == 0);
  assert(row_swap_positions(0, -1) == 0);
  puts("ok  Addons ordena catalogos e colecoes mesmo desligados");

  // Turning on at the TV has to survive a restart and be able to beat a hiding
  // received from the account, without marking as chosen the catalogs merely
  // seen.
  row_forget();
  usesFile = 1;
  remove("/tmp/fileirasui.txt");
  row_test_reload();
  row_register("local_on", "Local", "X", "movie", 1);
  assert(!row_on_local("local_on"));
  row_remove(0);
  assert(row_add(0, NULL) == 0);
  assert(row_on_local("local_on"));
  row_test_reload();
  assert(row_on_local("local_on"));
  row_remove(0);
  row_test_reload();
  assert(!row_on_local("local_on"));
  remove("/tmp/fileirasui.txt");
  usesFile = 0;
  row_forget();
  puts("ok  ativacao local persiste e pode ser retirada");

  // MOVING BETWEEN TURNED-ON ROWS THAT THE HOME HASN'T ASSEMBLED YET (newly
  // added, in the queue): the neighbor is the next turned-on one, and not "the
  // next one the home already has".
  row_forget();
  row_register("h1", "H1", "X", "movie", 4);
  row_register("h2", "H2", "X", "movie", 4);
  row_register("nova", "Nova", "Y", "movie", 4);
  { const char *home[] = { "h1", "h2" };
    row_mirror_order(home, NULL, 2);         // nova: ligada, inHome=0
    assert(row_move(1, 1) == 2);              // h2 swaps with nova, doesn't get stuck
    assert(!strcmp(row_key(1), "nova") && !strcmp(row_key(2), "h2"));
    assert(row_move(2, -1) == 1);             // e volta
    assert(row_move(1, -1) == 0);             // and goes up again, without getting stuck
  }
  puts("ok  moving between enabled rows home hasn't built yet");

  // ON THE HOME / IN THE QUEUE / OUT, AND THE QUEUE IS ONLY THE ORDER. Limit 4
  // (the minimum is 3), six turned on: the first four are on the home, the next
  // two in the queue, and removing one from the home makes the first in the
  // queue go up WITHOUT anyone touching it.
  row_forget();
  row_set_limit(4);
  { int j;
    const char *n[] = { "a", "b", "c", "d", "e", "f", "g" };
    for (j = 0; j < 7; j++) row_register(n[j], n[j], "X", "movie", 1);
    row_remove(6);                       // g fora
    assert(row_state(0) == ROW_IN_HOME && row_state(3) == ROW_IN_HOME);
    assert(row_state(4) == ROW_IN_QUEUE && row_state(5) == ROW_IN_QUEUE);
    assert(row_state(6) == ROW_OUTSIDE);
    assert(row_n_in_home() == 4 && row_n_queue() == 2);
    row_remove(1);                       // b leaves home
    assert(row_state(4) == ROW_IN_HOME); // e subiu sozinha
    assert(row_state(5) == ROW_IN_QUEUE);
    assert(row_n_queue() == 1);
    // ADD with the home full: goes to the END of the turned-on block, in the queue,
    // behind those already waiting — and the caller is told.
    { int est = -1, new_one = row_add(1, &est);   // b volta
      int pf = -1, pb = -1;
      assert(est == ROW_IN_QUEUE);
      assert(!strcmp(row_key(new_one), "b"));
      for (j = 0; j < row_n(); j++) { if (!strcmp(row_key(j), "f")) pf = j; if (!strcmp(row_key(j), "b")) pb = j; }
      assert(pf < pb); }                  // f was waiting before: stays in front
    assert(row_n_queue() == 2);
    // A LIMIT THAT GOES DOWN: whoever is left beyond it becomes OUT, not queue.
    row_set_limit(4);                // no change: nothing happens
    assert(row_n_queue() == 2);
    row_set_limit(3);
    assert(row_n_in_home() == 3 && row_n_queue() == 0);
    { int hidden = 0; for (j = 0; j < row_n(); j++) if (row_line_hidden(j)) hidden++;
      assert(hidden == 4); } }           // g, and the three pushed out
  puts("ok  queue: it's the order; removing promotes; a smaller limit sends out");

  // NORMALIZE: a turned-on one beyond the limit WITHOUT a queue mark becomes out;
  // the one the person put in the queue stays; the one the home draws (inHome)
  // stays.
  row_forget();
  row_set_limit(3);
  { int j, est = -1;
    const char *n[] = { "a", "b", "c", "d", "e", "f" };
    for (j = 0; j < 6; j++) row_register(n[j], n[j], "X", "movie", 1);
    // e: the home drew it (guaranteed slot) — mirrors it as on the home
    { const char *home[] = { "a", "b", "c", "e" }; row_mirror_order(home, NULL, 4); }
    // f: requested by the person with the home full
    { int pf = -1; for (j = 0; j < row_n(); j++) if (!strcmp(row_key(j), "f")) pf = j;
      row_add(pf, &est); assert(est == ROW_IN_QUEUE); }
    row_normalize();
    for (j = 0; j < row_n(); j++) {
      const char *k = row_key(j);
      if (!strcmp(k, "d")) assert(row_line_hidden(j));           // sobrou: fora
      if (!strcmp(k, "e")) assert(!row_line_hidden(j));          // on home: stays
      if (!strcmp(k, "f")) assert(!row_line_hidden(j) && row_state(j) == ROW_IN_QUEUE);
    } }
  puts("ok  normalizar: so a fila pedida fica alem do limite");

  // PRUNE: an addon catalog that vanished from the account goes out; the rest
  // stays. The list comes from the account of the PROFILE of this choice
  // (profileDaList == 1 == active profile).
  row_forget();
  { int j;
    const char *ids[] = { "addonvivo" }; const char *bases[] = { "https://vivo.example" };
    // Nothing seen == all candidates; but only an absent addon catalog falls.
    // Before: simulates a line read from disk (vista=0) for the ghost.
    usesFile = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha addonvivo_movie_top\t0\t0\t1\tTop\n");
      fprintf(f, "linha addonmorto_movie_top\t0\t0\t1\tFantasma\n");
      fprintf(f, "linha continue_watching\t0\t0\t1\tContinuar\n");
      fprintf(f, "linha collection_x\t0\t0\t1\tColecao\n");
      fclose(f); }
    row_set_profile(1);
    row_test_reload();
    assert(row_n() == 4);
    // The live one was SEEN in this session; the ghost wasn't. Only the ghost falls.
    row_register("addonvivo_movie_top", "Top", "Vivo", "movie", 5);
    assert(row_prune_catalogs(ids, bases, 1, 1) == 1);
    assert(row_n() == 3);
    for (j = 0; j < row_n(); j++) assert(strcmp(row_key(j), "addonmorto_movie_top") != 0);
    // Calling again takes nothing more out.
    assert(row_prune_catalogs(ids, bases, 1, 1) == 0);
    remove("/tmp/fileirasui-p1.txt");
    row_set_profile(0);
    usesFile = 0; }
  puts("ok  poda: catalogo de addon removido sai, app e colecao ficam");

  // THE STARTUP PRUNE ON THE C9 (24/09). Profile 1 has Meu Futebol, Pluto TV and
  // Bingecat on the account; the first pass reads the PACKAGE's art/addons.txt,
  // which doesn't have them. The prune ran with that list and erased his choices
  // from fileirasui-p1.txt — Pluto "off the home" came back on when the account
  // arrived.
  row_forget();
  { const char *ids[] = { "org.stremio.opensubtitlesv3", "app.xperience", "com.akashitv" };
    const char *bases[] = { "https://os.example", "https://xp.example", "https://ak.example" };
    int j, foundPluto = 0, foundBinge = 0, foundFut = 0;
    usesFile = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 16\nordem 1\n");
      fprintf(f, "linha app.xperience_movie_top\t0\t0\t1\t0\tTop\n");
      // Turned off on the TV: "Pluto TV - Channels" off the home.
      fprintf(f, "linha org.plutotv_tv_pluto\t1\t0\t1\t0\tPluto TV - Channels\n");
      // Forma escolhida (destaque largo).
      fprintf(f, "linha com.aicat.x.nuvio_movie_list\t0\t2\t1\t0\tList for you\n");
      // Intocada: ligada, tudo no padrao.
      fprintf(f, "linha org.meufutebol_tv_canais\t0\t0\t1\t0\tMeu Futebol\n");
      fclose(f); }
    row_set_profile(1);
    assert(row_n() == 4);
    // PACKAGE list (didn't come from the account): nothing goes out.
    assert(row_prune_catalogs(ids, bases, 3, 0) == 0);
    // List from ANOTHER profile's account (the 2nd, from the previous session):
    // nothing goes out.
    assert(row_prune_catalogs(ids, bases, 3, 2) == 0);
    assert(row_n() == 4);
    // List from THIS profile's account without those addons (really removed): only
    // the untouched line is a ghost. The turned-off one and the one with a shape
    // are choices.
    assert(row_prune_catalogs(ids, bases, 3, 1) == 1);
    assert(row_n() == 3);
    for (j = 0; j < row_n(); j++) {
      if (!strcmp(row_key(j), "org.plutotv_tv_pluto")) { foundPluto = 1; assert(row_line_hidden(j)); }
      if (!strcmp(row_key(j), "com.aicat.x.nuvio_movie_list")) { foundBinge = 1; assert(row_line_kind(j) == 2); }
      if (!strcmp(row_key(j), "org.meufutebol_tv_canais")) foundFut = 1;
    }
    assert(foundPluto && foundBinge && !foundFut);
    // And it stays hidden after re-reading the written file.
    row_test_reload();
    row_set_profile(0); row_set_profile(1);
    assert(row_hidden("org.plutotv_tv_pluto"));
    remove("/tmp/fileirasui-p1.txt");
    row_set_profile(0);
    usesFile = 0; }
  puts("ok  prune: package list or another profile's doesn't prune; a choice is never pruned");

  // NEW ADDON (guaranteed slot, cat_quota.h): only what this profile has never seen
  // and about which it hasn't decided anything.
  row_forget();
  { usesFile = 1;
    { FILE *f = fopen("/tmp/fileirasui-p1.txt", "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha org.visto_movie_a\t0\t0\t1\t0\tJa visto\n");
      fclose(f); }
    row_set_profile(1);
    assert(row_n() == 1);
    // Came from the file: the profile has already seen it.
    row_register("org.visto_movie_a", "Ja visto", "Visto", "movie", -1);
    assert(!row_addon_new("org.visto", "https://visto.example"));
    // Only registered in this session, nothing chosen: new.
    row_register("org.novo_movie_a", "New", "New", "movie", -1);
    row_register("org.novo_movie_b", "Novo B", "New", "movie", -1);
    assert(row_addon_new("org.novo", "https://novo.example"));
    // Never registered: new (discovery hasn't declared it yet).
    assert(row_addon_new("org.nunca", "https://nunca.example"));
    // One of its rows taken off the home: it stopped being new.
    { int j;
      for (j = 0; j < row_n(); j++) if (!strcmp(row_key(j), "org.novo_movie_b")) row_remove(j); }
    assert(!row_addon_new("org.novo", "https://novo.example"));
    // A similar prefix isn't the same addon.
    assert(row_addon_new("org.nov", "https://nov.example"));
    remove("/tmp/fileirasui-p1.txt");
    row_set_profile(0);
    usesFile = 0; }
  puts("ok  new addon: only the never-seen and unchosen");

  // FULL TABLE: what the home draws MUST fit in the list.
  //
  // The defect measured on the C9: 279 declared catalogs against a ceiling of
  // 192, and six rows drawn on the home that didn't exist on the rows screen —
  // with no way to move or turn them off. row_register refused silently.
  row_forget();
  { int j;
    char ch[32];
    for (j = 0; j < ROW_MAX; j++) {
      snprintf(ch, sizeof ch, "enche_%d", j);
      row_register(ch, ch, "X", "movie", 1);
    }
    assert(row_n() == ROW_MAX);
    // Nobody was seen nor is on the home: the last one is expendable and goes out.
    for (j = 0; j < ROW_MAX; j++) row_test_forget_view(j);
    row_register("chegou_depois", "Chegou depois", "Y", "movie", 3);
    assert(row_n() == ROW_MAX);
    assert(!strcmp(row_key(ROW_MAX - 1), "chegou_depois"));
    // THE TOP ONE ISN'T TOUCHED: the eviction comes off the end, not the top.
    assert(!strcmp(row_key(0), "enche_0"));
    // Whoever is on the home can't be evicted. Mark the last as drawn and check
    // that the victim becomes the previous one.
    { const char *home[1];
      home[0] = row_key(ROW_MAX - 1);
      row_mirror_order(home, NULL, 1);
      for (j = 0; j < ROW_MAX - 1; j++) row_test_forget_view(j);
      row_register("mais_uma", "Mais uma", "Y", "movie", 3);
      assert(row_n() == ROW_MAX);
      assert(!strcmp(row_key(ROW_MAX - 1), "mais_uma"));
      // "chegou_depois" stays on the list: it was on the home.
      { int found = 0;
        for (j = 0; j < row_n(); j++)
          if (!strcmp(row_key(j), "chegou_depois")) found = 1;
        assert(found); } } }
  puts("ok  full table evicts the dispensable and keeps what's on home");

  // AND THE PERSON'S CONFIGURATION ISN'T EVICTED FOR LACK OF SPACE: with all the
  // lines turned off (which is their choice), the new one stays out — but the log
  // says so, which was what was missing.
  row_forget();
  { int j;
    char ch[32];
    for (j = 0; j < ROW_MAX; j++) {
      snprintf(ch, sizeof ch, "cfg_%d", j);
      row_register(ch, ch, "X", "movie", 1);
      row_remove(j);                 // turns off: it's the person's choice
      row_test_forget_view(j);
    }
    assert(row_n() == ROW_MAX);
    row_register("nao_cabe", "Nao cabe", "Y", "movie", 3);
    assert(row_n() == ROW_MAX);
    for (j = 0; j < row_n(); j++) assert(strcmp(row_key(j), "nao_cabe") != 0); }
  puts("ok  full table doesn't evict what the person configured");

  // OUTSIDE THE QUOTA, BUT CHOOSABLE (#126). The catalog the declaration quota
  // didn't read enters through row_register_if_fits: it appears on the list
  // so it can be turned on, never evicts anybody, and row_chosen only answers
  // for it after the person puts it on the home.
  row_forget();
  { int j, i, state = -1;
    char ch[32];
    row_set_limit(3);
    for (j = 0; j < 5; j++) {
      snprintf(ch, sizeof ch, "cand_%d", j);
      row_register(ch, ch, "Ultra MAX", "movie", -1);
    }
    row_register_if_fits("ultra_150", "Ultra 150", "Ultra MAX", "movie");
    assert(row_n() == 6);
    assert(!strcmp(row_key(5), "ultra_150"));         // at the end, after the candidates
    assert(row_chosen("cand_0") == 0);               // dentro do limite
    assert(row_chosen("cand_2") == 2);
    assert(row_chosen("cand_3") == -1);              // ligada so por ter entrado
    assert(row_chosen("ultra_150") == -1);           // listed, not chosen
    assert(row_chosen("nao_existe") == -1);
    // The sheet opens (normalizes: what was left beyond the limit becomes "out"),
    // the person takes one off the home and puts the outside-the-quota one: now it
    // is chosen.
    row_normalize();
    assert(row_chosen("ultra_150") == -1);
    row_remove(0);
    assert(row_chosen("cand_0") == -1);              // hidden isn't a choice
    i = row_add(5, &state);
    assert(i >= 0 && state == ROW_IN_HOME);
    assert(row_chosen("ultra_150") >= 0);
    // Full table: the outside-the-quota registration stays out, silently, and
    // doesn't evict even an expendable line.
    row_forget();
    for (j = 0; j < ROW_MAX; j++) {
      snprintf(ch, sizeof ch, "cheia_%d", j);
      row_register(ch, ch, "X", "movie", -1);
      row_test_forget_view(j);
    }
    row_register_if_fits("sem_lugar", "Sem lugar", "X", "movie");
    assert(row_n() == ROW_MAX);
    for (j = 0; j < row_n(); j++) assert(strcmp(row_key(j), "sem_lugar") != 0);
    assert(!strcmp(row_key(ROW_MAX - 1), "cheia_767") || ROW_MAX != 768);
    row_set_limit(ROW_LIMIT_DEFAULT); }
  puts("ok  catalog outside the quota is listed, choosable and never evicts");

  // HIGHLIGHT SOURCE: survives the file, and a file written by a version that
  // doesn't know it stays valid.
  row_forget();
  usesFile = 1;
  remove("/tmp/fileirasui.txt");
  row_test_reload();
  assert(!strcmp(row_hero_source(), ""));          // padrao: automatico
  row_register("continuar", "Continue Watching", "", "", 5);
  row_set_hero_source("*");
  assert(!strcmp(row_hero_source(), "*"));
  row_test_reload();
  assert(!strcmp(row_hero_source(), "*"));         // came from the file
  row_set_hero_source("continuar");
  row_test_reload();
  assert(!strcmp(row_hero_source(), "continuar"));
  // File from an EARLIER version (without the `hero` line): reads without
  // complaint and the highlight goes back to automatic, instead of inheriting
  // garbage.
  { FILE *f = fopen("/tmp/fileirasui.txt", "w");
    assert(f);
    fputs("limite 7\nordem 1\nlinha continuar\t0\t0\t1\t0\tContinuar assistindo\n", f);
    fclose(f); }
  row_test_reload();
  assert(!strcmp(row_hero_source(), ""));
  puts("ok  spotlight source writes, reads and tolerates an old file");

  // SEED ONLY FOR PROFILE 1. The old fileirasui.txt is the choice of whoever used
  // the app before profiles — who always synced profile 1. The owner's report on
  // the C9: profile 2 opened with 1's order, limit and highlight. A profile with
  // no file of its own that isn't 1 starts from the default.
  row_forget();
  usesFile = 1;
  remove("/tmp/fileirasui-p1.txt");
  remove("/tmp/fileirasui-p2.txt");
  { FILE *f = fopen("/tmp/fileirasui.txt", "w");
    assert(f);
    fputs("limite 11\nordem 1\nhero *\nlinha catDoUm\t0\t0\t1\t0\tDo perfil 1\n", f);
    fclose(f); }
  row_set_profile(2);
  assert(row_limit() == ROW_LIMIT_DEFAULT);
  assert(row_n() == 0);
  assert(!row_has_order());
  assert(!strcmp(row_hero_source(), ""));
  row_set_profile(1);
  assert(row_limit() == 11);
  assert(row_n() == 1 && !strcmp(row_key(0), "catDoUm"));
  assert(!strcmp(row_hero_source(), "*"));
  // Going back to 2 still has nothing from 1 (and the highlight resets, as before).
  row_set_profile(2);
  assert(row_n() == 0 && !strcmp(row_hero_source(), "") && row_limit() == ROW_LIMIT_DEFAULT);
  remove("/tmp/fileirasui.txt");
  remove("/tmp/fileirasui-p1.txt");
  remove("/tmp/fileirasui-p2.txt");
  row_set_profile(0);
  usesFile = 0;
  puts("ok  old fileirasui.txt seeds only profile 1");

  puts("fileiras: tudo ok");
  return 0;
}
