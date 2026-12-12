// THE ART PATH HELD BY DRAWING MUST NOT DIE IN THE MIDDLE OF THE FRAME.
//
// The field log (LG, 1.3.3, 1.4.1 and 1.4.3) showed the texture cache trying
// to open a "path" that was binary garbage:
//
//   [tex] decode falhou (Couldn't open ���̑C) tam=-1 magica=00000000: ���̑C
//
// right after the home was reassembled with the addons' catalogs. The cache
// copies the string at request time (tex_get_limit), so the garbage already
// came from whoever asked. And whoever asks, on the home, passes the raw
// `item->backdrop` — a pointer INTO the catalog's item block, obtained by
// cat_item() on the draw thread, without a lock.
//
// The block was swapped on the discovery thread (cat_set_all,
// cat_swap_resume, cat_append*) and the old one died at the NEXT
// swap. Two swaps within one frame — per-row publication at startup, or the
// assembly publishing alongside the "Continue watching" thread — freed the
// block the frame was still reading. `backdrop` is the FIRST field of CatItem:
// item 0's backdrop is the first byte of the block, exactly where malloc
// writes the free-list pointer. That's why the garbage was only a few bytes
// and ended in a NUL.
//
// WHAT THIS TEST PROVES (run with SANITIZE=1 so ASan flags the use):
//   1. an art pointer taken at the start of the frame survives SEVERAL swaps
//      within the same frame;
//   2. the same holds mixing the three kinds of swap;
//   3. the retired block is freed after the next frame has started —
//      memory doesn't grow without bound.
//
//   SANITIZE=1 bash tests/catvida.sh
#include "../src/catalog.h"
#include "../src/progress.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// --- DOUBLES (the same as tests/catfileira.c) --------------------------------
int         settings_lang_english(void) { return 0; }
const char *i18n(const char *s)         { return s; }
const char *data_dir(void)             { return ""; }
const char *session_user(void)        { return ""; }
int         profiles_active(void)          { return 1; }
const char *desc_genre_pt(const char *g) { return g; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

#define N_ITEMS 4
static CatItem batch[N_ITEMS];
static CatRow row_i[1];

static void publish(int gen) {
  int i;
  memset(batch, 0, sizeof batch);
  memset(row_i, 0, sizeof row_i);
  for (i = 0; i < N_ITEMS; i++) {
    snprintf(batch[i].backdrop, sizeof batch[i].backdrop,
             "https://images.metahub.space/background/medium/tt%07d/img", gen * 10 + i);
    snprintf(batch[i].imdb, sizeof batch[i].imdb, "tt%07d", gen * 10 + i);
    snprintf(batch[i].title_text, sizeof batch[i].title_text, "G%d-%d", gen, i);
  }
  snprintf(row_i[0].key2, sizeof row_i[0].key2, "continue_watching");
  row_i[0].ini = 0; row_i[0].n = N_ITEMS;
  cat_set_all(batch, N_ITEMS, row_i, 1);
}

// What tex_get_limit does with the path right at entry: walks the whole
// string (hashPath) and copies it into the slot.
static void requestTexture(const char *path_str, char *slot, size_t n) {
  unsigned long h = 2166136261UL;
  const char *s;
  for (s = path_str; *s; s++) { h ^= (unsigned char)*s; h *= 16777619UL; }
  (void)h;
  strncpy(slot, path_str, n - 1);
  slot[n - 1] = 0;
}

int main(void) {
  char slot[512];

  // 1. Two discovery publications within ONE home frame.
  publish(1);
  cat_frame();
  {
    const CatItem *ci = cat_item(0);          // home: art_by_identity(0)
    const char *art_img = ci->backdrop;           // hero_art_url_card: cru
    publish(2);                               // fio da descoberta
    publish(3);                               // again, in the same frame
    requestTexture(art_img, slot, sizeof slot);     // drawArtHero -> tex_get_hero
    assert(!strcmp(slot, "https://images.metahub.space/background/medium/tt0000010/img"));
    printf("ok  arte pega no quadro sobrevive a duas trocas no mesmo quadro\n");
  }

  // 2. The three kinds of swap, each with its own garbage beforehand: the mix
  //    freed, through the swap "of the other kind", a block the frame was
  //    still reading.
  cat_frame();
  {
    const char *art_img = cat_item(0)->backdrop;
    CatItem extra;
    memset(&extra, 0, sizeof extra);
    snprintf(extra.backdrop, sizeof extra.backdrop, "https://x.invalid/extra");
    snprintf(extra.imdb, sizeof extra.imdb, "tt9999999");
    cat_append(&extra);                   // detail/vertudo/biblioteca
    cat_append_batch(&extra, 1, NULL);     // busca/contalib
    cat_swap_resume(batch, 2);             // fioContinuar
    publish(4);
    cat_append(&extra);
    cat_append_batch(&extra, 1, NULL);
    cat_swap_resume(batch, 3);
    requestTexture(art_img, slot, sizeof slot);
    assert(!strncmp(slot, "https://images.metahub.space/background/medium/", 47));
    printf("ok  sete trocas misturadas no mesmo quadro nao matam a arte em uso\n");
  }

  // 3. After the frames pass, what was retired is actually freed.
  cat_frame();
  cat_frame();
  assert(cat_blocks_retired() <= 1);
  printf("ok  blocos aposentados sao liberados na virada do quadro (%d restando)\n",
         cat_blocks_retired());

  // 4. With no frames at all (draw thread stalled), the ceiling holds memory
  //    down.
  {
    int k;
    for (k = 0; k < 50; k++) publish(10 + k);
    assert(cat_blocks_retired() <= 16);
    printf("ok  sem virada de quadro o numero de blocos aposentados tem teto (%d)\n",
           cat_blocks_retired());
  }

  printf("catvida: tudo ok\n");
  return 0;
}
